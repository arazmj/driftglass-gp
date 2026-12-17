class_name Driftglass
extends Node

const HOME := ["solo", "trial", "split", "lan", "garage", "options", "guide", "exit"]
const ROUNDS := [1, 3, 5]
const CONFIG := "user://driver.cfg"
const VERSION := "1.0.0"
var prefs := {
	"driver": "Racer", "model": 0, "paint": 0, "model2": 1, "paint2": 1,
	"effects": 7, "music": 4, "camera": 0, "camera2": 0, "automatic": false,
	"motion": true, "fullscreen": false
}
var view := RaceView.new()
var audio := Synth.new()
var net := Lan.new()
var ui := Dash.new()
var race: Race
var seats: Array[int] = []
var ghost: Ghost
var records: Array[float] = []
var page := ""
var mode := "solo"
var rows: Array = []
var cursor := 0
var track := 0
var laps := 3
var level := 1
var address := ""
var local_ips := ""
var notice := ""
var notice_time := 0.0
var page_time := 0.0
var using_pad := false
var pads := []
var smoke := false
var _stick := Vector2i.ZERO
var _editing := ""
var _joining := false
var _quitting := false


func _ready() -> void:
	smoke = "--smoke" in OS.get_cmdline_user_args()
	get_tree().auto_accept_quit = false
	add_child(view)
	add_child(audio)
	# A peer's audio/display setup can change Godot's generated node names.
	net.name = "LAN"
	add_child(net)
	net.lobby_changed.connect(_lobby)
	net.grid_ready.connect(_network_start)
	net.closed.connect(_disconnected)
	ui.app = self
	add_child(ui)
	pads = Input.get_connected_joypads()
	Input.joy_connection_changed.connect(_pad_change)
	if not smoke:
		_load_prefs()
	for i in Circuit.NAMES.size():
		records.append(Ghost.new(i, not smoke).best)
	_apply_settings()
	_menu("home")
	if smoke:
		for stream: AudioStreamOggVorbis in Synth.TRACKS:
			if not stream.loop or stream.get_length() <= 0:
				push_error("Invalid race soundtrack")
				get_tree().quit(1)
				return
		laps = 1
		start_local()


func _notification(what: int) -> void:
	if what == NOTIFICATION_WM_CLOSE_REQUEST:
		quit_game()


func quit_game(code := 0) -> void:
	if _quitting:
		return
	_quitting = true
	set_process(false)
	set_physics_process(false)
	set_process_input(false)
	net.close()
	if DisplayServer.get_name() != "headless":
		# Leave the mixer time to release active playbacks before engine teardown.
		for voice: AudioStreamPlayer in audio.get_children():
			voice.stop()
		await get_tree().create_timer(0.12).timeout
	get_tree().quit(code)


func _pad_change(_id: int, _connected: bool) -> void:
	pads = Input.get_connected_joypads()
	_stick = Vector2i.ZERO


func _load_prefs() -> void:
	var file := ConfigFile.new()
	var err := file.load(CONFIG)
	if err != OK:
		if err != ERR_FILE_NOT_FOUND:
			notify("Could not read driver settings: " + error_string(err))
		return
	for key in prefs:
		var value: Variant = file.get_value("driver", key, prefs[key])
		if typeof(value) == typeof(prefs[key]):
			prefs[key] = value
	prefs.driver = String(prefs.driver).strip_edges().left(12)
	if prefs.driver.is_empty():
		prefs.driver = "Racer"
	for key in ["model", "model2", "camera", "camera2"]:
		prefs[key] = clampi(prefs[key], 0, 2)
	for key in ["paint", "paint2"]:
		prefs[key] = clampi(prefs[key], 0, Race.PAINT.size() - 1)
	prefs.effects = clampi(prefs.effects, 0, 10)
	prefs.music = clampi(prefs.music, 0, 10)


func _save_prefs() -> void:
	if smoke:
		return
	var file := ConfigFile.new()
	for key in prefs:
		file.set_value("driver", key, prefs[key])
	var err := file.save(CONFIG)
	if err != OK:
		notify("Could not save driver settings: " + error_string(err))


func _apply_settings() -> void:
	audio.effects = prefs.effects / 10.0
	audio.music = prefs.music / 10.0
	view.camera_mode[0] = prefs.camera
	view.camera_mode[1] = prefs.camera2
	if DisplayServer.get_name() != "headless":
		var full := DisplayServer.window_get_mode() == DisplayServer.WINDOW_MODE_FULLSCREEN
		if full != prefs.fullscreen:
			DisplayServer.window_set_mode(DisplayServer.WINDOW_MODE_FULLSCREEN if prefs.fullscreen else DisplayServer.WINDOW_MODE_WINDOWED)


func notify(message: String) -> void:
	notice = message
	notice_time = 4.8


func _menu(next: String, focus := 0) -> void:
	page = next
	page_time = 0.0
	Input.mouse_mode = Input.MOUSE_MODE_HIDDEN if page == "race" else Input.MOUSE_MODE_VISIBLE
	match page:
		"home":
			rows = HOME
		"setup":
			rows = ["start", "track", "laps"]
			if mode != "trial":
				rows.append("level")
			if mode == "split":
				rows.append_array(["model2", "paint2"])
			rows.append("back")
		"garage":
			rows = ["model", "paint", "driver", "back"]
		"options":
			rows = ["effects", "music", "automatic", "camera", "motion", "fullscreen", "back"]
		"guide":
			rows = ["back"]
		"lan":
			rows = ["host", "join", "address", "driver", "back"]
		"connecting":
			rows = ["cancel"]
		"lobby":
			rows = ["launch", "track", "laps", "leave"] if net.hosting else ["leave"]
		"pause":
			rows = ["resume", "leave"] if net.active else ["resume", "restart", "home"]
		"results":
			if net.active:
				rows = ["rematch", "leave"] if net.hosting else ["leave"]
			else:
				rows = ["restart", "change", "home"]
		"race":
			rows = []
	cursor = clampi(focus, 0, maxi(0, rows.size() - 1))
	ui.reset_menu()
	if page not in ["race", "pause", "results"]:
		race = null
		ghost = null
		seats.clear()
		_showroom()


func _showroom() -> void:
	var second: bool = page == "setup" and rows[cursor] in ["model2", "paint2"]
	var model: int = prefs.model2 if second else prefs.model
	var color: int = prefs.paint2 if second else prefs.paint
	if view.course and view.course.index == track and view.vehicles.size() == 1:
		var current := view.vehicles[0]
		if current.model == model and current.paint == Race.PAINT[color] and view.cameras[0].h_offset != 0:
			return
	var course := view.course if view.course and view.course.index == track else Circuit.new(track)
	view.showroom(course, model, color)


func _profile() -> Dictionary:
	return Race.profile(prefs.driver, prefs.model, prefs.paint)


func start_local() -> void:
	var players := [_profile()]
	if mode == "split":
		players.append(Race.profile("Player 2", prefs.model2, prefs.paint2))
	var grid := Race.grid(players, mode != "trial")
	race = Race.new(view.course, grid, mode, laps, level)
	seats.clear()
	for car in race.cars:
		if not car.bot:
			seats.append(car.slot)
	ghost = Ghost.new(track, not smoke) if mode == "trial" else null
	view.grid(race, seats, ghost)
	_menu("race")


func _lobby() -> void:
	track = net.track
	laps = net.laps
	if page != "lobby":
		_menu("lobby")
	else:
		_showroom()


func _network_start(session: Race, seat: int) -> void:
	race = session
	seats = [seat]
	view.grid(race, seats, null)
	_menu("race")


func _disconnected(reason: String) -> void:
	if _quitting:
		return
	_menu("lan", 1 if not address.is_empty() else 0)
	if not reason.is_empty():
		notify(reason)


func _host() -> void:
	var err := net.host(_profile(), track, laps)
	if err != OK:
		notify("Cannot host on UDP %d: %s" % [Lan.PORT, error_string(err)])
		return
	var ips := PackedStringArray()
	for ip in IP.get_local_addresses():
		if ip.begins_with("192.168.") or ip.begins_with("10.") or (ip.begins_with("172.") and int(ip.get_slice(".", 1)) in range(16, 32)):
			ips.append(ip)
	local_ips = "    ".join(ips.slice(0, 3)) if not ips.is_empty() else "Use your LAN IP address"


func _join() -> void:
	if not address.is_valid_ip_address():
		select(rows.find("address"))
		_edit("address", true)
		return
	var err := net.join(address, _profile())
	if err != OK:
		notify("Could not connect: " + error_string(err))
	else:
		_menu("connecting")


func _edit(key: String, joining := false) -> void:
	_editing = key
	_joining = joining
	# Don't dispatch the opener to the newly focused field as a submit.
	get_viewport().set_input_as_handled()
	ui.edit_text(cursor, prefs.driver if key == "driver" else address, key == "driver")


func submit_text(text: String) -> void:
	var field := _editing
	_editing = ""
	ui.stop_edit()
	text = text.strip_edges()
	if field == "driver":
		if text.is_empty():
			notify("Enter a driver name.")
			return
		prefs.driver = text.left(12)
		_save_prefs()
	elif field == "address":
		if not text.is_valid_ip_address():
			notify("Enter an IP address, for example 192.168.1.42")
			return
		address = text
		if _joining:
			_join()
		else:
			select(rows.find("join"))


func select(index: int) -> void:
	if rows.is_empty() or index < 0 or index >= rows.size() or index == cursor:
		return
	cursor = index
	audio.cue("click", 0.85 + 0.056 * index, 0.28)
	if page == "setup" and mode == "split":
		_showroom()


func activate(dir := 0) -> void:
	if rows.is_empty() or (page == "results" and page_time < 0.48):
		return
	var item: String = rows[cursor]
	if dir != 0 and item not in ["track", "laps", "level"] and (not prefs.has(item) or item == "driver"):
		return
	audio.cue("click", 1.64)
	notice_time = 0.0
	var step := 1 if dir == 0 else dir
	match item:
		"solo", "trial", "split":
			mode = item
			_menu("setup")
		"garage", "guide", "options", "lan":
			if item == "lan":
				mode = item
			_menu(item)
		"exit":
			quit_game()
		"back":
			back()
		"start", "restart":
			start_local()
		"resume":
			_menu("race")
		"change":
			_menu("setup", 1)
		"home":
			_menu("home", HOME.find(mode))
		"track", "laps", "level":
			if item == "track":
				track = posmod(track + step, Circuit.NAMES.size())
				_showroom()
			elif item == "level":
				level = posmod(level + step, Race.LEVELS.size())
			else:
				laps = ROUNDS[posmod(ROUNDS.find(laps) + step, ROUNDS.size())]
			if net.hosting:
				net.track = track
				net.laps = laps
				net.update_lobby()
		"driver", "address":
			_edit(item)
		"host":
			_host()
		"join":
			_join()
		"launch":
			if net.roster.size() >= 2:
				net.start()
			else:
				notify("Wait for another driver to join.")
		"cancel", "leave":
			net.close()
		"rematch":
			net.back_to_lobby()
		_:
			_adjust(item, step)


func _adjust(item: String, step: int) -> void:
	match item:
		"paint", "paint2":
			prefs[item] = posmod(prefs[item] + step, Race.PAINT.size())
			_showroom()
		"model", "model2":
			prefs[item] = posmod(prefs[item] + step, Race.CHASSIS.size())
			_showroom()
		"camera", "camera2":
			prefs[item] = posmod(prefs[item] + step, RaceView.CAMERAS.size())
		"music", "effects":
			prefs[item] = clampi(prefs[item] + step, 0, 10)
		"motion", "automatic", "fullscreen":
			prefs[item] = not prefs[item]
	_apply_settings()
	_save_prefs()


func back() -> void:
	match page:
		"home":
			select(HOME.find("exit"))
		"race":
			_menu("pause")
		"pause":
			_menu("race")
		"lobby", "connecting":
			net.close()
		"results":
			if net.active:
				net.close()
			else:
				_menu("home", HOME.find(mode))
		"setup":
			_menu("home", HOME.find(mode))
		_:
			_menu("home", HOME.find(page))


func _input(event: InputEvent) -> void:
	if smoke:
		return
	if not _editing.is_empty():
		if event.is_action_pressed("ui_cancel"):
			_editing = ""
			ui.stop_edit()
			get_viewport().set_input_as_handled()
		elif event is InputEventMouseButton and event.pressed and not ui.editor.get_global_rect().has_point(event.position):
			submit_text(ui.editor.text)
		return
	if event is InputEventMouseMotion and page != "race":
		if event.relative.length_squared() > 1.0:
			using_pad = false
			select(ui.hit(event.position))
	elif event is InputEventMouseButton and event.pressed and page != "race":
		if event.button_index == MOUSE_BUTTON_LEFT:
			var index := ui.hit(event.position)
			var swatch := ui.swatch(event.position)
			if swatch >= 0:
				select(rows.find("paint"))
				_adjust("paint", swatch - prefs.paint)
			elif index != -1:
				select(index)
				activate(ui.side(event.position, index))
			elif ui.back_hit.has_point(event.position):
				back()
		elif event.button_index == MOUSE_BUTTON_RIGHT:
			back()
	elif event is InputEventKey and event.pressed and not event.echo:
		using_pad = false
		if event.keycode == KEY_F11:
			_adjust("fullscreen", 1)
		elif event.keycode == KEY_ESCAPE or (event.physical_keycode == KEY_P and race and page != "results"):
			back()
		elif page == "race":
			match event.physical_keycode:
				KEY_C: _camera(0)
				KEY_M: _camera(1)
				KEY_R: _reset(0)
				KEY_SLASH: _reset(1)
		else:
			match event.keycode:
				KEY_ENTER, KEY_KP_ENTER, KEY_SPACE: activate()
				KEY_UP, KEY_W: _move(0, -1)
				KEY_DOWN, KEY_S, KEY_TAB: _move(0, 1)
				KEY_LEFT, KEY_A: _move(-1, 0)
				KEY_RIGHT, KEY_D: _move(1, 0)
	elif event is InputEventJoypadButton and event.pressed:
		using_pad = true
		var pad := pads.find(event.device)
		if event.button_index == JOY_BUTTON_START and page in ["race", "pause"]:
			back()
		elif page == "race":
			if event.button_index == JOY_BUTTON_Y:
				_camera(pad)
			elif event.button_index == JOY_BUTTON_B:
				_reset(pad)
		else:
			match event.button_index:
				JOY_BUTTON_A: activate()
				JOY_BUTTON_B: back()
				JOY_BUTTON_DPAD_UP: _move(0, -1)
				JOY_BUTTON_DPAD_DOWN: _move(0, 1)
				JOY_BUTTON_DPAD_LEFT: _move(-1, 0)
				JOY_BUTTON_DPAD_RIGHT: _move(1, 0)


func _move(x: int, y: int) -> void:
	if x != 0 and page == "results":
		select(posmod(cursor + x, rows.size()))
	elif x != 0:
		activate(x)
	elif not rows.is_empty():
		select(posmod(cursor + y, rows.size()))


func _camera(player: int) -> void:
	if player >= 0 and player < seats.size():
		_adjust("camera" if player == 0 else "camera2", 1)


func _reset(player: int) -> void:
	if player >= 0 and player < seats.size():
		if net.active:
			net.recover()
		else:
			race.recover(race.cars[seats[player]])


func _key(key: Key) -> bool:
	return Input.is_physical_key_pressed(key)


func controls(player: int) -> Vector4:
	if page == "pause":
		return Vector4(0, -0.42, 0, 0)
	var first := player == 0
	var arrows := not first or seats.size() == 1
	var left := (first and _key(KEY_A)) or (arrows and _key(KEY_LEFT))
	var right := (first and _key(KEY_D)) or (arrows and _key(KEY_RIGHT))
	var gas := (first and _key(KEY_W)) or (arrows and _key(KEY_UP))
	var brake := (first and _key(KEY_S)) or (arrows and _key(KEY_DOWN))
	var steer := float(right) - float(left)
	var throttle := float(gas or prefs.automatic)
	var stopping := float(brake)
	var drift := _key(KEY_SPACE if first else KEY_COMMA)
	var boost := _key(KEY_SHIFT if first else KEY_PERIOD)
	if player < pads.size():
		var id: int = pads[player]
		var analog := Input.get_joy_axis(id, JOY_AXIS_LEFT_X)
		if absf(analog) > 0.14 and not (left or right):
			steer = signf(analog) * (absf(analog) - 0.14) / 0.86
		throttle = maxf(throttle, Input.get_joy_axis(id, JOY_AXIS_TRIGGER_RIGHT))
		stopping = maxf(stopping, Input.get_joy_axis(id, JOY_AXIS_TRIGGER_LEFT))
		drift = drift or Input.is_joy_button_pressed(id, JOY_BUTTON_A)
		boost = boost or Input.is_joy_button_pressed(id, JOY_BUTTON_X)
	return Vector4(steer, -stopping if stopping > 0.08 else throttle, float(drift), float(boost))


func _physics_process(_dt: float) -> void:
	if not race or (page != "race" and not (net.active and page == "pause")):
		return
	if net.active:
		net.drive(controls(0))
	else:
		for i in seats.size():
			var car := race.cars[seats[i]]
			car.command = race.autopilot(car) if smoke else controls(i)
		race.step()
		if ghost:
			var err := ghost.update(race)
			if err != OK:
				notify("Record not saved: " + error_string(err))
			records[track] = ghost.best
	if race.complete:
		audio.cue("bell", 1.98, 0.67)
		_menu("results")
		if smoke:
			if race.cars[seats[0]].finish > 0.0 and race.cars[seats[0]].laps_done() == 1:
				print("DRIFTGLASS SMOKE PASSED: ", VERSION, " / ", OS.get_name(), " / ", race.tick, " ticks")
				get_tree().quit()
			else:
				get_tree().quit(1)


func _process(dt: float) -> void:
	page_time += dt
	notice_time -= dt
	if not pads.is_empty() and _editing.is_empty():
		var stick := Vector2(Input.get_joy_axis(pads[0], JOY_AXIS_LEFT_X), Input.get_joy_axis(pads[0], JOY_AXIS_LEFT_Y))
		var step := Vector2i.ZERO
		if absf(stick.y) > 0.61:
			step.y = int(signf(stick.y))
		elif absf(stick.x) > 0.61:
			step.x = int(signf(stick.x))
		if step != Vector2i.ZERO and _stick == Vector2i.ZERO and page != "race":
			using_pad = true
			_move(step.x, step.y)
		_stick = step
	var live := page == "race" or (page == "pause" and net.active)
	if live and not net.loading:
		var age := net.snapshot_age if net.active and not net.hosting else 0.0
		view.render(race, seats, ghost, dt, age, not prefs.motion)
	elif not race:
		view.orbit(dt, page == "garage", not prefs.motion)
	audio.update(dt, race, seats, live and not net.loading)
	ui.queue_redraw()
