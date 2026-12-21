
extends TextureRect

const SCREEN_WIDTH: int = 256
const SCREEN_HEIGHT: int = 240

# Standard 64-color NES palette, stored as RGB values.
var NES_PALETTE: PackedInt32Array = PackedInt32Array([
	0x666666, 0x002A88, 0x1412A7, 0x3B00A4,
	0x5C007E, 0x6E0040, 0x6C0600, 0x561D00,
	0x333500, 0x0B4800, 0x005200, 0x004F08,
	0x00404D, 0x000000, 0x000000, 0x000000,
	0xADADAD, 0x155FD9, 0x4240FF, 0x7527FE,
	0xA01ACC, 0xB71E7B, 0xB53120, 0x994E00,
	0x6B6D00, 0x388700, 0x0C9300, 0x008F32,
	0x007C8D, 0x000000, 0x000000, 0x000000,
	0xFFFEFF, 0x64B0FF, 0x9290FF, 0xC676FF,
	0xF36AFF, 0xFE6ECC, 0xFE8170, 0xEA9E22,
	0xBCBE00, 0x88D800, 0x5CE430, 0x45E082,
	0x48CDDE, 0x4F4F4F, 0x000000, 0x000000,
	0xFFFEFF, 0xC0DFFF, 0xD3D2FF, 0xE8C8FF,
	0xFBC2FF, 0xFEC4EA, 0xFECCC5, 0xF7D8A5,
	0xE4E594, 0xCFEF96, 0xBDF4AB, 0xB3F3CC,
	0xB5EBF2, 0xB8B8B8, 0x000000, 0x000000
])

@export var ppu_path: NodePath = NodePath("../CPU/PPU")

var ppu: Node
var screen_image: Image
var screen_texture: ImageTexture
var last_frame: int = -1

# One byte per pixel. Nonzero means the background pixel is opaque.
var background_opaque: PackedByteArray = PackedByteArray()

# Tracks pixels already claimed by a higher-priority sprite.
var sprite_claimed: PackedByteArray = PackedByteArray()


func _ready() -> void:
	ppu = get_node_or_null(ppu_path)

	if ppu == null:
		push_error("NES Renderer: Could not find the PPU at " + str(ppu_path))
		return

	screen_image = Image.create(
		SCREEN_WIDTH,
		SCREEN_HEIGHT,
		false,
		Image.FORMAT_RGBA8
	)

	screen_texture = ImageTexture.create_from_image(screen_image)
	texture = screen_texture

	background_opaque.resize(SCREEN_WIDTH * SCREEN_HEIGHT)
	sprite_claimed.resize(SCREEN_WIDTH * SCREEN_HEIGHT)

	custom_minimum_size = Vector2(SCREEN_WIDTH, SCREEN_HEIGHT)
	expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	stretch_mode = TextureRect.STRETCH_SCALE
	texture_filter = CanvasItem.TEXTURE_FILTER_NEAREST

	_render_frame()


func _process(_delta: float) -> void:
	if ppu == null:
		return

	var current_frame: int = int(ppu.get("frame"))

	if current_frame != last_frame:
		last_frame = current_frame
		_render_frame()


func _render_frame() -> void:
	if ppu == null:
		return

	var pattern_ram: PackedByteArray = ppu.get("pattern_ram")
	var nametable_ram: PackedByteArray = ppu.get("nametable_ram")
	var palette_ram: PackedByteArray = ppu.get("palette_ram")
	var oam: PackedByteArray = ppu.get("oam")

	if pattern_ram.size() < 8192:
		return
	if nametable_ram.size() < 1024:
		return
	if palette_ram.size() < 32:
		return
	if oam.size() < 256:
		return

	var control: int = int(ppu.get("control"))
	var mask: int = int(ppu.get("mask"))

	var pixels := PackedByteArray()
	pixels.resize(SCREEN_WIDTH * SCREEN_HEIGHT * 4)
	background_opaque.fill(0)
	sprite_claimed.fill(0)

	# Start with the universal background color.
	var backdrop: Color = _get_nes_color(palette_ram[0])

	for pixel_index in range(SCREEN_WIDTH * SCREEN_HEIGHT):
		var offset: int = pixel_index * 4
		pixels[offset] = int(backdrop.r * 255.0)
		pixels[offset + 1] = int(backdrop.g * 255.0)
		pixels[offset + 2] = int(backdrop.b * 255.0)
		pixels[offset + 3] = 255

	# Draw the background.
	if (mask & 0x08) != 0:
		_render_background(
			pixels,
			pattern_ram,
			nametable_ram,
			palette_ram,
			control,
			mask
		)

	# Draw sprites over the background.
	if (mask & 0x10) != 0:
		_render_sprites(
			pixels,
			pattern_ram,
			palette_ram,
			oam,
			control,
			mask
		)

	screen_image.set_data(
		SCREEN_WIDTH,
		SCREEN_HEIGHT,
		false,
		Image.FORMAT_RGBA8,
		pixels
	)

	screen_texture.update(screen_image)


func _render_background(
	pixels: PackedByteArray,
	pattern_ram: PackedByteArray,
	nametable_ram: PackedByteArray,
	palette_ram: PackedByteArray,
	control: int,
	mask: int
) -> void:
	var pattern_base: int = 0

	if (control & 0x10) != 0:
		pattern_base = 0x1000

	for tile_y in range(30):
		for tile_x in range(32):
			var tile_index: int = tile_y * 32 + tile_x
			var tile_id: int = nametable_ram[tile_index]
			var tile_address: int = pattern_base + tile_id * 16

			var attribute_address: int = (
				960
				+ (tile_y >> 2) * 8
				+ (tile_x >> 2)
			)

			var attribute: int = nametable_ram[attribute_address]

			var quadrant_shift: int = (
				((tile_y & 2) << 1)
				| (tile_x & 2)
			)

			var palette_number: int = (
				(attribute >> quadrant_shift) & 0x03
			)

			for pixel_y in range(8):
				var row_address: int = tile_address + pixel_y
				var low_plane: int = pattern_ram[row_address]
				var high_plane: int = pattern_ram[row_address + 8]

				for pixel_x in range(8):
					var screen_x: int = tile_x * 8 + pixel_x
					var screen_y: int = tile_y * 8 + pixel_y

					# Background clipping in the leftmost eight pixels.
					if screen_x < 8 and (mask & 0x02) == 0:
						continue

					var bit: int = 7 - pixel_x

					var color_value: int = (
						((low_plane >> bit) & 1)
						| (((high_plane >> bit) & 1) << 1)
					)

					var palette_index: int = 0

					if color_value != 0:
						palette_index = (
							palette_number * 4 + color_value
						)

						var opaque_offset: int = (
							screen_y * SCREEN_WIDTH + screen_x
						)
						background_opaque[opaque_offset] = 1

					var nes_color: int = (
						palette_ram[palette_index] & 0x3F
					)

					var rgb: int = NES_PALETTE[nes_color]

					var pixel_offset: int = (
						(screen_y * SCREEN_WIDTH + screen_x) * 4
					)

					pixels[pixel_offset] = (rgb >> 16) & 0xFF
					pixels[pixel_offset + 1] = (rgb >> 8) & 0xFF
					pixels[pixel_offset + 2] = rgb & 0xFF
					pixels[pixel_offset + 3] = 255


func _render_sprites(
	pixels: PackedByteArray,
	pattern_ram: PackedByteArray,
	palette_ram: PackedByteArray,
	oam: PackedByteArray,
	control: int,
	mask: int
) -> void:
	var sprite_height: int = 16 if (control & 0x20) != 0 else 8
	var sprite_zero_hit: bool = false
	var sprite_overflow: bool = false

	# Process scanlines independently. Only the first eight in-range
	# sprites are rendered on each scanline.
	for screen_y in range(SCREEN_HEIGHT):
		var scanline_sprites: Array[int] = []

		for sprite_index in range(64):
			var base: int = sprite_index * 4

			# NES OAM Y is the scanline above the sprite's first row.
			var sprite_y: int = int(oam[base]) + 1

			if (
				screen_y >= sprite_y
				and screen_y < sprite_y + sprite_height
			):
				if scanline_sprites.size() < 8:
					scanline_sprites.append(sprite_index)
				else:
					sprite_overflow = true
					break

		# Process sprites in OAM order. The first nontransparent sprite
		# owns an overlapping pixel, even if it is behind the background.
		for sprite_index in scanline_sprites:
			var base: int = sprite_index * 4
			var sprite_y: int = int(oam[base]) + 1
			var tile_index: int = int(oam[base + 1])
			var attributes: int = int(oam[base + 2])
			var sprite_x: int = int(oam[base + 3])

			var row: int = screen_y - sprite_y

			if (attributes & 0x80) != 0:
				row = sprite_height - 1 - row

			var pattern_address: int

			if sprite_height == 8:
				var table_base: int = (
					0x1000 if (control & 0x08) != 0 else 0
				)
				pattern_address = table_base + tile_index * 16 + row
			else:
				# In 8x16 mode, tile bit 0 selects the pattern table.
				var table_base: int = (tile_index & 1) * 0x1000
				var tile_number: int = tile_index & 0xFE

				if row >= 8:
					tile_number += 1
					row -= 8

				pattern_address = (
					table_base + tile_number * 16 + row
				)

			var low_plane: int = pattern_ram[pattern_address]
			var high_plane: int = pattern_ram[pattern_address + 8]

			for pixel_x in range(8):
				var screen_x: int = sprite_x + pixel_x

				if screen_x >= SCREEN_WIDTH:
					break

				if screen_x < 8 and (mask & 0x04) == 0:
					continue

				var bit: int

				if (attributes & 0x40) != 0:
					bit = pixel_x
				else:
					bit = 7 - pixel_x

				var color_value: int = (
					((low_plane >> bit) & 1)
					| (((high_plane >> bit) & 1) << 1)
				)

				# Sprite palette color zero is transparent.
				if color_value == 0:
					continue

				var pixel_index: int = (
					screen_y * SCREEN_WIDTH + screen_x
				)

				# Lower OAM indices have priority over higher indices.
				if sprite_claimed[pixel_index] != 0:
					continue

				sprite_claimed[pixel_index] = 1

				var bg_opaque: bool = (
					(mask & 0x08) != 0
					and background_opaque[pixel_index] != 0
				)

				# Sprite-zero hit requires opaque pixels from both layers.
				# It cannot occur at screen X = 255.
				if (
					sprite_index == 0
					and bg_opaque
					and screen_x < 255
					and (mask & 0x18) == 0x18
				):
					sprite_zero_hit = true

				# Attribute bit 5 puts the sprite behind opaque background.
				if (attributes & 0x20) != 0 and bg_opaque:
					continue

				var palette_index: int = (
					0x10 + (attributes & 0x03) * 4 + color_value
				)

				var nes_color: int = (
					palette_ram[palette_index] & 0x3F
				)

				var rgb: int = NES_PALETTE[nes_color]
				var pixel_offset: int = pixel_index * 4

				pixels[pixel_offset] = (rgb >> 16) & 0xFF
				pixels[pixel_offset + 1] = (rgb >> 8) & 0xFF
				pixels[pixel_offset + 2] = rgb & 0xFF
				pixels[pixel_offset + 3] = 255

	# Update PPU status flags without disturbing VBlank or other flags.
	var current_status: int = int(ppu.get("status"))

	if sprite_overflow:
		current_status |= 0x20

	if sprite_zero_hit:
		current_status |= 0x40

	ppu.set("status", current_status)


func _get_nes_color(color_index: int) -> Color:
	var rgb: int = NES_PALETTE[color_index & 0x3F]

	return Color8(
		(rgb >> 16) & 0xFF,
		(rgb >> 8) & 0xFF,
		rgb & 0xFF
	)
