
extends Control

@onready var cpu = $CPU

var rom_dialog: FileDialog
var status_label: Label


func _process(_delta: float) -> void:
	var buttons := 0

	if Input.is_key_pressed(KEY_X):
		buttons |= 0x01 # A
	if Input.is_key_pressed(KEY_Z):
		buttons |= 0x02 # B
	if Input.is_key_pressed(KEY_SHIFT):
		buttons |= 0x04 # Select
	if Input.is_key_pressed(KEY_P):
		buttons |= 0x08 # Start
	if Input.is_key_pressed(KEY_UP):
		buttons |= 0x10 # Up
	if Input.is_key_pressed(KEY_DOWN):
		buttons |= 0x20 # Down
	if Input.is_key_pressed(KEY_LEFT):
		buttons |= 0x40 # Left
	if Input.is_key_pressed(KEY_RIGHT):
		buttons |= 0x80 # Right
	
	cpu.set_controller_buttons(buttons)


func _ready() -> void:
	var layout := VBoxContainer.new()
	layout.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	layout.add_theme_constant_override("separation", 8)
	add_child(layout)

	var load_button := Button.new()
	load_button.text = "Load ROM"
	load_button.pressed.connect(_open_rom_dialog)
	layout.add_child(load_button)

	status_label = Label.new()
	status_label.text = "No ROM loaded."
	layout.add_child(status_label)

	rom_dialog = FileDialog.new()
	rom_dialog.title = "Select NES ROM"
	rom_dialog.file_mode = FileDialog.FILE_MODE_OPEN_FILE
	rom_dialog.access = FileDialog.ACCESS_FILESYSTEM
	rom_dialog.filters = PackedStringArray([
		"*.nes ; NES ROM files"
	])
	rom_dialog.use_native_dialog = true
	rom_dialog.file_selected.connect(_on_rom_selected)
	add_child(rom_dialog)


func _open_rom_dialog() -> void:
	rom_dialog.popup_centered_ratio(0.75)


func _on_rom_selected(path: String) -> void:
	var result: bool = cpu.load_ines_rom(path)

	if result:
		status_label.text = "Loaded: " + path.get_file()
	else:
		status_label.text = "Failed to load ROM. Check the Output panel."
