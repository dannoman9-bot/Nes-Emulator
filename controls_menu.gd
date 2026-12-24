extends PanelContainer

const DEFAULT_JSON_PATH := "user://controls.json"
const JOY_DEADZONE := 0.5

const DEFAULT_ACTIONS := {
	"nes_a":          ["A Button",      [KEY_Z],            [JOY_BUTTON_A]],
	"nes_b":          ["B Button",      [KEY_X],            [JOY_BUTTON_X]],
	"nes_select":     ["Select",        [KEY_SHIFT],        [JOY_BUTTON_BACK]],
	"nes_start":      ["Start",         [KEY_ENTER],        [JOY_BUTTON_START]],
	"nes_up":         ["D-Pad Up",      [KEY_UP, KEY_W],    [JOY_BUTTON_DPAD_UP]],
	"nes_down":       ["D-Pad Down",    [KEY_DOWN, KEY_S],  [JOY_BUTTON_DPAD_DOWN]],
	"nes_left":       ["D-Pad Left",    [KEY_LEFT, KEY_A],  [JOY_BUTTON_DPAD_LEFT]],
	"nes_right":      ["D-Pad Right",   [KEY_RIGHT, KEY_D], [JOY_BUTTON_DPAD_RIGHT]],
	"emu_save_state": ["Save State",    [KEY_F5],           [JOY_BUTTON_LEFT_SHOULDER]],
	"emu_load_state": ["Load State",    [KEY_F8],           [JOY_BUTTON_RIGHT_SHOULDER]],
	"emu_slowdown":   ["Hold Slowdown", [KEY_TAB],          [JOY_BUTTON_Y]],
	"emu_save_slot_0":   ["Save Slot 0", [KEY_1]],
	"emu_load_slot_0":   ["Load Slot 0", [KEY_2]]
}

const JOY_BUTTON_NAMES := {
	JOY_BUTTON_A: "Pad A",
	JOY_BUTTON_B: "Pad B",
	JOY_BUTTON_X: "Pad X",
	JOY_BUTTON_Y: "Pad Y",
	JOY_BUTTON_BACK: "Pad Select",
	JOY_BUTTON_START: "Pad Start",
	JOY_BUTTON_LEFT_SHOULDER: "Pad LB",
	JOY_BUTTON_RIGHT_SHOULDER: "Pad RB",
	JOY_BUTTON_DPAD_UP: "Pad Up",
	JOY_BUTTON_DPAD_DOWN: "Pad Down",
	JOY_BUTTON_DPAD_LEFT: "Pad Left",
	JOY_BUTTON_DPAD_RIGHT: "Pad Right",
}

const MOUSE_BUTTON_NAMES := {
	MOUSE_BUTTON_LEFT: "Mouse Left",
	MOUSE_BUTTON_RIGHT: "Mouse Right",
	MOUSE_BUTTON_MIDDLE: "Mouse Middle",
	MOUSE_BUTTON_WHEEL_UP: "Wheel Up",
	MOUSE_BUTTON_WHEEL_DOWN: "Wheel Down",
	MOUSE_BUTTON_XBUTTON1: "Mouse X1",
	MOUSE_BUTTON_XBUTTON2: "Mouse X2",
}

@onready var button_list: VBoxContainer = $ButtonList

var listening_action: String = ""
var listening_label: Label = null
var binding_labels: Dictionary = {}
var save_dialog: FileDialog
var load_dialog: FileDialog

func _ready() -> void:
	_setup_default_actions()
	_setup_file_dialogs()
	_load_json(DEFAULT_JSON_PATH)
	_build_ui()
	set_process_input(false)

func _setup_default_actions() -> void:
	for action in DEFAULT_ACTIONS:
		if not InputMap.has_action(action):
			InputMap.add_action(action, JOY_DEADZONE)
		if InputMap.action_get_events(action).is_empty():
			_apply_default_to_action(action)

func _setup_file_dialogs() -> void:
	save_dialog = FileDialog.new()
	save_dialog.file_mode = FileDialog.FILE_MODE_SAVE_FILE
	save_dialog.access = FileDialog.ACCESS_FILESYSTEM
	save_dialog.filters = PackedStringArray(["*.json ; Control Profiles"])
	save_dialog.current_file = "nes_controls.json"
	save_dialog.file_selected.connect(_on_save_file_selected)
	add_child(save_dialog)

	load_dialog = FileDialog.new()
	load_dialog.file_mode = FileDialog.FILE_MODE_OPEN_FILE
	load_dialog.access = FileDialog.ACCESS_FILESYSTEM
	load_dialog.filters = PackedStringArray(["*.json ; Control Profiles"])
	load_dialog.file_selected.connect(_on_load_file_selected)
	add_child(load_dialog)

func _apply_default_to_action(action: String) -> void:
	InputMap.action_erase_events(action)
	for keycode in DEFAULT_ACTIONS[action][1]:
		var k := InputEventKey.new()
		k.physical_keycode = keycode
		InputMap.action_add_event(action, k)
	for btn in DEFAULT_ACTIONS[action][2]:
		var jb := InputEventJoypadButton.new()
		jb.button_index = btn
		InputMap.action_add_event(action, jb)

func _build_ui() -> void:
	for child in button_list.get_children():
		child.queue_free()
	binding_labels.clear()

	for action in DEFAULT_ACTIONS:
		var row := HBoxContainer.new()
		row.add_theme_constant_override("separation", 8)

		var name_lbl := Label.new()
		name_lbl.text = DEFAULT_ACTIONS[action][0]
		name_lbl.custom_minimum_size = Vector2(120, 0)

		var binds_lbl := Label.new()
		binds_lbl.text = _get_action_binding_text(action)
		binds_lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		binds_lbl.clip_text = true

		var add_btn := Button.new()
		add_btn.text = "+ Add"
		add_btn.pressed.connect(_start_rebind.bind(action, binds_lbl))

		var clear_btn := Button.new()
		clear_btn.text = "Clear"
		clear_btn.pressed.connect(_clear_action.bind(action, binds_lbl))

		row.add_child(name_lbl)
		row.add_child(binds_lbl)
		row.add_child(add_btn)
		row.add_child(clear_btn)
		button_list.add_child(row)
		binding_labels[action] = binds_lbl

	# Bottom bar: Save Preset / Load Preset / Reset Defaults
	var footer := HBoxContainer.new()
	footer.add_theme_constant_override("separation", 8)

	var save_btn := Button.new()
	save_btn.text = "Save Preset..."
	save_btn.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	save_btn.pressed.connect(func(): save_dialog.popup_centered(Vector2i(600, 400)))

	var load_btn := Button.new()
	load_btn.text = "Load Preset..."
	load_btn.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	load_btn.pressed.connect(func(): load_dialog.popup_centered(Vector2i(600, 400)))

	var reset_btn := Button.new()
	reset_btn.text = "Reset Defaults"
	reset_btn.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	reset_btn.pressed.connect(_reset_defaults)

	footer.add_child(save_btn)
	footer.add_child(load_btn)
	footer.add_child(reset_btn)
	button_list.add_child(footer)

func _start_rebind(action: String, lbl: Label) -> void:
	listening_action = action
	listening_label = lbl
	lbl.text = "Press key, mouse button, or pad input (Esc to cancel)..."
	await get_tree().process_frame
	set_process_input(true)

func _input(event: InputEvent) -> void:
	if listening_action.is_empty():
		return

	var valid_event: InputEvent = null

	if event is InputEventKey and event.pressed and not event.echo:
		if event.physical_keycode == KEY_ESCAPE:
			_finish_rebind()
			get_viewport().set_input_as_handled()
			return
		var k := InputEventKey.new()
		k.physical_keycode = event.physical_keycode
		valid_event = k

	elif event is InputEventMouseButton and event.pressed:
		var mb := InputEventMouseButton.new()
		mb.button_index = event.button_index
		valid_event = mb

	elif event is InputEventJoypadButton and event.pressed:
		var jb := InputEventJoypadButton.new()
		jb.button_index = event.button_index
		valid_event = jb

	elif event is InputEventJoypadMotion and abs(event.axis_value) > 0.7:
		var ja := InputEventJoypadMotion.new()
		ja.axis = event.axis
		ja.axis_value = sign(event.axis_value)
		valid_event = ja

	if valid_event != null:
		get_viewport().set_input_as_handled()
		if not InputMap.action_has_event(listening_action, valid_event):
			InputMap.action_add_event(listening_action, valid_event)
			_save_json(DEFAULT_JSON_PATH)
		_finish_rebind()

func _finish_rebind() -> void:
	if listening_label != null and not listening_action.is_empty():
		listening_label.text = _get_action_binding_text(listening_action)
	listening_action = ""
	listening_label = null
	set_process_input(false)

func _clear_action(action: String, lbl: Label) -> void:
	InputMap.action_erase_events(action)
	lbl.text = "Unbound"
	_save_json(DEFAULT_JSON_PATH)

func _refresh_all_labels() -> void:
	for action in DEFAULT_ACTIONS:
		if binding_labels.has(action):
			binding_labels[action].text = _get_action_binding_text(action)

func _get_action_binding_text(action: String) -> String:
	var parts: Array[String] = []
	for ev in InputMap.action_get_events(action):
		if ev is InputEventKey:
			parts.append(OS.get_keycode_string(ev.physical_keycode))
		elif ev is InputEventMouseButton:
			parts.append(MOUSE_BUTTON_NAMES.get(ev.button_index, "Mouse " + str(ev.button_index)))
		elif ev is InputEventJoypadButton:
			parts.append(JOY_BUTTON_NAMES.get(ev.button_index, "Pad " + str(ev.button_index)))
		elif ev is InputEventJoypadMotion:
			var dir := "+" if ev.axis_value > 0 else "-"
			parts.append("Axis %d (%s)" % [ev.axis, dir])
	return ", ".join(parts) if not parts.is_empty() else "Unbound"

func _on_save_file_selected(path: String) -> void:
	_save_json(path)

func _on_load_file_selected(path: String) -> void:
	_load_json(path)
	_save_json(DEFAULT_JSON_PATH)
	_refresh_all_labels()

func _save_json(path: String) -> void:
	var data := {}
	for action in DEFAULT_ACTIONS:
		var list := []
		for ev in InputMap.action_get_events(action):
			if ev is InputEventKey:
				list.append({"type": "key", "code": ev.physical_keycode})
			elif ev is InputEventMouseButton:
				list.append({"type": "mouse", "btn": ev.button_index})
			elif ev is InputEventJoypadButton:
				list.append({"type": "joy_btn", "btn": ev.button_index})
			elif ev is InputEventJoypadMotion:
				list.append({"type": "joy_axis", "axis": ev.axis, "val": ev.axis_value})
		data[action] = list

	var file := FileAccess.open(path, FileAccess.WRITE)
	if file != null:
		file.store_string(JSON.stringify(data, "\t"))
		file.close()

func _load_json(path: String) -> void:
	if not FileAccess.file_exists(path):
		return
	var file := FileAccess.open(path, FileAccess.READ)
	if file == null:
		return
	var parsed = JSON.parse_string(file.get_as_text())
	file.close()

	if typeof(parsed) != TYPE_DICTIONARY:
		return

	for action in DEFAULT_ACTIONS:
		if parsed.has(action) and typeof(parsed[action]) == TYPE_ARRAY:
			InputMap.action_erase_events(action)
			for item in parsed[action]:
				if typeof(item) != TYPE_DICTIONARY:
					continue
				match item.get("type", ""):
					"key":
						var k := InputEventKey.new()
						k.physical_keycode = int(item.get("code", 0))
						InputMap.action_add_event(action, k)
					"mouse":
						var mb := InputEventMouseButton.new()
						mb.button_index = int(item.get("btn", 0))
						InputMap.action_add_event(action, mb)
					"joy_btn":
						var jb := InputEventJoypadButton.new()
						jb.button_index = int(item.get("btn", 0))
						InputMap.action_add_event(action, jb)
					"joy_axis":
						var ja := InputEventJoypadMotion.new()
						ja.axis = int(item.get("axis", 0))
						ja.axis_value = float(item.get("val", 0.0))
						InputMap.action_add_event(action, ja)

func _reset_defaults() -> void:
	for action in DEFAULT_ACTIONS:
		_apply_default_to_action(action)
	_refresh_all_labels()
	_save_json(DEFAULT_JSON_PATH)
