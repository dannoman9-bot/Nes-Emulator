
extends Node
#class_name NESPPU

# NES PPU timing.
const SCREEN_WIDTH: int = 256
const SCREEN_HEIGHT: int = 240
const DOTS_PER_SCANLINE: int = 341
const SCANLINES_PER_FRAME: int = 262
const VBLANK_SCANLINE: int = 241
const PRE_RENDER_SCANLINE: int = 261

# CPU-visible PPU registers.
var control: int = 0
var mask: int = 0
var status: int = 0
var oam_address: int = 0

# PPU memory.
var pattern_ram: PackedByteArray = PackedByteArray()
var nametable_ram: PackedByteArray = PackedByteArray()
var palette_ram: PackedByteArray = PackedByteArray()
var oam: PackedByteArray = PackedByteArray()

# PPU scrolling/address registers.
var vram_address: int = 0
var temporary_address: int = 0
var fine_x: int = 0
var write_toggle: bool = false
var read_buffer: int = 0
var open_bus: int = 0

# Timing position.
var dot: int = 0
var scanline: int = PRE_RENDER_SCANLINE
var frame: int = 0

signal nmi_requested


func _ready() -> void:
	pattern_ram.resize(0x2000)
	pattern_ram.fill(0)

	nametable_ram.resize(0x0800)
	nametable_ram.fill(0)

	palette_ram.resize(0x20)
	palette_ram.fill(0)

	oam.resize(0x100)
	oam.fill(0)


# Called with three PPU cycles per CPU cycle.
func clock(ppu_cycles: int) -> void:
	for i in range(ppu_cycles):
		dot += 1

		if scanline == VBLANK_SCANLINE and dot == 1:
			status |= 0x80

			if (control & 0x80) != 0:
				nmi_requested.emit()

		if scanline == PRE_RENDER_SCANLINE and dot == 1:
			status &= 0x1F

		if dot >= DOTS_PER_SCANLINE:
			dot = 0
			scanline += 1

			if scanline >= SCANLINES_PER_FRAME:
				scanline = 0
				frame += 1


# CPU reads $2000-$2007.
func cpu_read_register(register_address: int) -> int:
	var result: int = open_bus
	
	
	match register_address & 7:
		2: # PPUSTATUS
			result = (status & 0xE0) | (open_bus & 0x1F)
			status &= 0x7F
			write_toggle = false

		4: # OAMDATA
			result = oam[oam_address]

		7: # PPUDATA
			var address: int = vram_address & 0x3FFF
			var value: int = ppu_read(address)

			if address < 0x3F00:
				result = read_buffer
				read_buffer = value
			else:
				result = value
				read_buffer = ppu_read((address - 0x1000) & 0x3FFF)

			vram_address = (
				vram_address + (32 if (control & 0x04) != 0 else 1)
			) & 0x7FFF

		_:
			# Other PPU registers are not directly readable.
			result = open_bus

	open_bus = result & 0xFF
	return open_bus


# CPU writes $2000-$2007.
func cpu_write_register(register_address: int, value: int) -> void:
	value &= 0xFF
	open_bus = value

	match register_address & 7:
		0: # PPUCTRL
			control = value
			temporary_address = (
				(temporary_address & 0xF3FF) | ((value & 3) << 10)
			)

			if (control & 0x80) != 0 and (status & 0x80) != 0:
				nmi_requested.emit()

		1: # PPUMASK
			mask = value

		3: # OAMADDR
			oam_address = value

		4: # OAMDATA
			oam[oam_address] = value
			oam_address = (oam_address + 1) & 0xFF

		5: # PPUSCROLL
			if not write_toggle:
				fine_x = value & 7
				temporary_address = (
					(temporary_address & 0xFFE0) | (value >> 3)
				)
				write_toggle = true
			else:
				temporary_address = (
					(temporary_address & 0x8C1F)
					| ((value & 0xF8) << 2)
					| ((value & 7) << 12)
				)
				write_toggle = false

		6: # PPUADDR
			if not write_toggle:
				temporary_address = (
					(temporary_address & 0x00FF) | ((value & 0x3F) << 8)
				)
				write_toggle = true
			else:
				temporary_address = (
					(temporary_address & 0x7F00) | value
				)
				vram_address = temporary_address
				write_toggle = false

		7: # PPUDATA
			ppu_write(vram_address & 0x3FFF, value)
			vram_address = (
				vram_address + (32 if (control & 0x04) != 0 else 1)
			) & 0x7FFF


func ppu_read(address: int) -> int:
	address &= 0x3FFF

	if address < 0x2000:
		return pattern_ram[address]

	if address < 0x3F00:
		var index: int = (address - 0x2000) % 0x1000
		return nametable_ram[index % 0x0800]

	var palette_index: int = (address - 0x3F00) % 0x20

	# Palette mirrors.
	if palette_index == 0x10:
		palette_index = 0
	elif palette_index == 0x14:
		palette_index = 4
	elif palette_index == 0x18:
		palette_index = 8
	elif palette_index == 0x1C:
		palette_index = 12

	return palette_ram[palette_index]


func ppu_write(address: int, value: int) -> void:
	address &= 0x3FFF
	value &= 0xFF

	if address < 0x2000:
		pattern_ram[address] = value
		return

	if address < 0x3F00:
		var index: int = (address - 0x2000) % 0x1000
		nametable_ram[index % 0x0800] = value
		return

	var palette_index: int = (address - 0x3F00) % 0x20

	if palette_index == 0x10:
		palette_index = 0
	elif palette_index == 0x14:
		palette_index = 4
	elif palette_index == 0x18:
		palette_index = 8
	elif palette_index == 0x1C:
		palette_index = 12

	palette_ram[palette_index] = value
