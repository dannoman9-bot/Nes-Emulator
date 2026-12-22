extends PanelContainer

const CONFIG_PATH := "user://controls.cfg"
const JOY_DEADZONE := 0.5

# Action -> [Display Name, Default Key, Default Joypad Button]
const DEFAULT_ACTIONS := {
	"nes_a":          ["A Button",      KEY_Z,     JOY_BUTTON_A],
	"nes_b":          ["B Button",      KEY_X,     JOY_BUTTON_X],
	"nes_select":     ["Select",        KEY_SHIFT, JOY_BUTTON_BACK],
	"nes_start":      ["Start",         KEY_ENTER, JOY_BUTTON_START],
	"nes_up":         ["D-Pad Up",      KEY_UP,    JOY_BUTTON_DPAD_UP],
	"nes_down":       ["D-Pad Down",    KEY_DOWN,  JOY_BUTTON_DPAD_DOWN],
	"nes_left":       ["D-Pad Left",    KEY_LEFT,  JOY_BUTTON_DPAD_LEFT],
	"nes_right":      ["D-Pad Right",   KEY_RIGHT, JOY_BUTTON_DPAD_RIGHT],
	"emu_save_state": ["Save State",    KEY_F5,    JOY_BUTTON_LEFT_SHOULDER],
	"emu_load_state": ["Load State",    KEY_F8,    JOY_BUTTON_RIGHT_SHOULDER],
	"emu_slowdown":   ["Hold Slowdown", KEY_TAB,   JOY_BUTTON_Y],
}

const JOY_BUTTON_NAMES := {
	JOY_BUTTON_A: "Pad A / Cross",
	JOY_BUTTON_B: "Pad B / Circle",
	JOY_BUTTON_X: "Pad X / Square",
	JOY_BUTTON_Y: "Pad Y / Triangle",
	JOY_BUTTON_BACK: "Pad Back / Select",
	JOY_BUTTON_GUIDE: "Pad Guide",
	JOY_BUTTON_START: "Pad Start",
	JOY_BUTTON_LEFT_STICK: "Pad L3",
	JOY_BUTTON_RIGHT_STICK: "Pad R3",
	JOY_BUTTON_LEFT_SHOULDER: "Pad LB / L1",
	JOY_BUTTON_RIGHT_SHOULDER: "Pad RB / R1",
	JOY_BUTTON_DPAD_UP: "Pad D-Pad Up",
	JOY_BUTTON_DPAD_DOWN: "Pad D-Pad Down",
	JOY_BUTTON_DPAD_LEFT: "Pad D-Pad Left",
	JOY_BUTTON_DPAD_RIGHT: "Pad D-Pad Right",
}

@onready var button_list: VBoxContainer = $ButtonList

var listening_action: String = ""
var listening_button: Button = null
var action_buttons: Dictionary = {}

func _ready() -> void:
	_setup_default_actions()
	_load_bindings()
	_build_ui()
	set_process_input(false)

func _setup_default_actions() -> void:
	for action in DEFAULT_ACTIONS:
		if not InputMap.has_action(action):
			InputMap.add_action(action, JOY_DEADZONE)
		if InputMap.action_get_events(action).is_empty():
			_add_default_events(action)

func _add_default_events(action: String) -> void:
	var key_ev := InputEventKey.new()
	key_ev.physical_keycode = DEFAULT_ACTIONS[action][1]
	InputMap.action_add_event(action, key_ev)

	var joy_ev := InputEventJoypadButton.new()
	joy_ev.button_index = DEFAULT_ACTIONS[action][2]
	InputMap.action_add_event(action, joy_ev)

func _build_ui() -> void:
	for child in button_list.get_children():
		child.queue_free()
	action_buttons.clear()

	for action in DEFAULT_ACTIONS:
		var row := HBoxContainer.new()
		var label := Label.new()
		label.text = DEFAULT_ACTIONS[action][0]
		label.size_flags_horizontal = Control.SIZE_EXPAND_FILL

		var btn := Button.new()
		btn.custom_minimum_size = Vector2(210, 0)
		btn.text = _get_action_binding_text(action)
		btn.pressed.connect(_start_rebind.bind(action, btn))

		row.add_child(label)
		row.add_child(btn)
		button_list.add_child(row)
		action_buttons[action] = btn

	var reset_btn := Button.new()
	reset_btn.text = "Reset Defaults"
	reset_btn.pressed.connect(_reset_defaults)
	button_list.add_child(reset_btn)

func _start_rebind(action: String, btn: Button) -> void:
	listening_action = action
	listening_button = btn
	btn.text = "Press key or pad button..."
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
		var key_ev := InputEventKey.new()
		key_ev.physical_keycode = event.physical_keycode
		valid_event = key_ev

	elif event is InputEventJoypadButton and event.pressed:
		var joy_ev := InputEventJoypadButton.new()
		joy_ev.button_index = event.button_index
		valid_event = joy_ev

	elif event is InputEventJoypadMotion and abs(event.axis_value) > 0.7:
		var motion_ev := InputEventJoypadMotion.new()
		motion_ev.axis = event.axis
		motion_ev.axis_value = sign(event.axis_value)
		valid_event = motion_ev

	if valid_event != null:
		get_viewport().set_input_as_handled()
		# Replace only the matching device type (keep keyboard binding when rebinding gamepad, and vice versa!)
		_replace_device_event(listening_action, valid_event)
		_save_bindings()
		_finish_rebind()

func _finish_rebind() -> void:
	if listening_button != null and not listening_action.is_empty():
		listening_button.text = _get_action_binding_text(listening_action)
	listening_action = ""
	listening_button = null
	set_process_input(false)

func _replace_device_event(action: String, new_event: InputEvent) -> void:
	var is_new_key := new_event is InputEventKey
	var existing := InputMap.action_get_events(action)
	for ev in existing:
		if is_new_key and ev is InputEventKey:
			InputMap.action_erase_event(action, ev)
		elif not is_new_key and (ev is InputEventJoypadButton or ev is InputEventJoypadMotion):
			InputMap.action_erase_event(action, ev)
	InputMap.action_add_event(action, new_event)

func _get_action_binding_text(action: String) -> String:
	var parts: Array[String] = []
	for ev in InputMap.action_get_events(action):
		if ev is InputEventKey:
			parts.append(OS.get_keycode_string(ev.physical_keycode))
		elif ev is InputEventJoypadButton:
			parts.append(JOY_BUTTON_NAMES.get(ev.button_index, "Pad Btn " + str(ev.button_index)))
		elif ev is InputEventJoypadMotion:
			var dir := "+" if ev.axis_value > 0 else "-"
			parts.append("Axis %d (%s)" % [ev.axis, dir])
	return " / ".join(parts) if not parts.is_empty() else "Unbound"

func _save_bindings() -> void:
	var cfg := ConfigFile.new()
	for action in DEFAULT_ACTIONS:
		var serialized: Array = []
		for ev in InputMap.action_get_events(action):
			if ev is InputEventKey:
				serialized.append({"type": "key", "code": ev.physical_keycode})
			elif ev is InputEventJoypadButton:
				serialized.append({"type": "joy_btn", "btn": ev.button_index})
			elif ev is InputEventJoypadMotion:
				serialized.append({"type": "joy_axis", "axis": ev.axis, "val": ev.axis_value})
		cfg.set_value("controls", action, serialized)
	cfg.save(CONFIG_PATH)

func _load_bindings() -> void:
	var cfg := ConfigFile.new()
	if cfg.load(CONFIG_PATH) != OK:
		return
	var needs_resave := false
	for action in DEFAULT_ACTIONS:
		if cfg.has_section_key("controls", action):
			var raw = cfg.get_value("controls", action)
			if typeof(raw) != TYPE_ARRAY:
				# Old single-int format from earlier script; migrate it cleanly
				if typeof(raw) == TYPE_INT:
					InputMap.action_erase_events(action)
					var k := InputEventKey.new()
					k.physical_keycode = raw
					InputMap.action_add_event(action, k)
					var jb := InputEventJoypadButton.new()
					jb.button_index = DEFAULT_ACTIONS[action][2]
					InputMap.action_add_event(action, jb)
					needs_resave = true
				continue

			InputMap.action_erase_events(action)
			for item in raw:
				match item.get("type", ""):
					"key":
						var k := InputEventKey.new()
						k.physical_keycode = item["code"]
						InputMap.action_add_event(action, k)
					"joy_btn":
						var jb := InputEventJoypadButton.new()
						jb.button_index = item["btn"]
						InputMap.action_add_event(action, jb)
					"joy_axis":
						var ja := InputEventJoypadMotion.new()
						ja.axis = item["axis"]
						ja.axis_value = item["val"]
						InputMap.action_add_event(action, ja)
	if needs_resave:
		_save_bindings()


func _reset_defaults() -> void:
	for action in DEFAULT_ACTIONS:
		InputMap.action_erase_events(action)
		_add_default_events(action)
		if action_buttons.has(action):
			action_buttons[action].text = _get_action_binding_text(action)
	_save_bindings()
