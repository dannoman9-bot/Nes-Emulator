
extends Control

@onready var cpu = $CPU

var rom_dialog: FileDialog
var status_label: Label


func _process(_delta: float) -> void:
	var buttons := 0

	if Input.is_action_pressed("nes_a"):
		buttons |= 0x01 # A
	if Input.is_action_pressed("nes_b"):
		buttons |= 0x02 # B
	if Input.is_action_pressed("nes_select"):
		buttons |= 0x04 # Select
	if Input.is_action_pressed("nes_start"):
		buttons |= 0x08 # Start
	if Input.is_action_pressed("nes_up"):
		buttons |= 0x10 # Up
	if Input.is_action_pressed("nes_down"):
		buttons |= 0x20 # Down
	if Input.is_action_pressed("nes_left"):
		buttons |= 0x40 # Left
	if Input.is_action_pressed("nes_right"):
		buttons |= 0x80 # Right
	
	if Input.is_action_just_pressed("emu_save_state"):
		cpu.save_quick_state()
	if Input.is_action_just_pressed("emu_load_state"):
		cpu.load_quick_state()
	
	cpu.set_controller_buttons(buttons)
	
	if Input.is_action_just_pressed("emu_slowdown"):
		cpu.set_speed_scale(0.5)
	if Input.is_action_just_released("emu_slowdown"):
		cpu.set_speed_scale(1)
	if Input.is_action_just_pressed("emu_save_slot_0"):
		cpu.save_state_slot(0)
	if Input.is_action_just_pressed("emu_load_slot_0"):
		cpu.load_state_slot(0)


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
