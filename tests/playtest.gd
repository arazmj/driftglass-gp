extends SceneTree

# Exercise the real menu/input path, then drive with the same controller as rivals.
class TestDriver extends Driftglass:
	var pilot := false

	func _load_prefs() -> void:
		pass

	func _save_prefs() -> void:
		pass

	func controls(player: int) -> Vector4:
		if not pilot:
			return super.controls(player)
		return race.autopilot(race.cars[seats[player]])


var game := TestDriver.new()
var capture := "--capture" in OS.get_cmdline_user_args()
var failures := 0


func _initialize() -> void:
	play.call_deferred()


func check(condition: bool, message: String) -> void:
	if not condition:
		failures += 1
		push_error(message)


func snap(label: String) -> void:
	await process_frame
	if capture:
		await RenderingServer.frame_post_draw
		var file := ProjectSettings.globalize_path("res://../.build/" + label + ".png")
		check(root.get_texture().get_image().save_png(file) == OK, "Cannot save " + file)
		print("Frame: ", label)


func key(code: Key, down: bool, character := 0) -> void:
	var event := InputEventKey.new()
	event.keycode = code
	event.physical_keycode = code
	event.pressed = down
	event.unicode = character
	Input.parse_input_event(event)
	Input.flush_buffered_events()


func tap(code: Key) -> void:
	key(code, true)
	key(code, false)


func type_text(value: String) -> void:
	for i in value.length():
		var code := value.to_upper().unicode_at(i) as Key
		key(code, true, value.unicode_at(i))
		key(code, false)


func choose(id: String) -> void:
	var index := game.rows.find(id)
	check(index >= 0, "Missing menu item " + id)
	game.select(index)
	tap(KEY_ENTER)


func drive(until: float) -> void:
	while game.page == "race" and game.race.clock < until:
		await physics_frame


func play() -> void:
	root.add_child(game)
	await snap("home")
	tap(KEY_ENTER)
	check(game.page == "setup", "Keyboard selection")
	await snap("setup")
	game.laps = 1
	tap(KEY_ENTER)
	check(game.page == "race", "Race start")
	await snap("grid")
	key(KEY_W, true)
	await drive(2.0)
	key(KEY_W, false)
	var player := game.race.cars[game.seats[0]]
	check(player.speed > 18.0, "Accelerator input")
	tap(KEY_ESCAPE)
	var paused := game.race.clock
	await snap("pause")
	await physics_frame
	check(paused == game.race.clock, "Paused clock")
	tap(KEY_ESCAPE)
	key(KEY_D, true)
	key(KEY_SPACE, true)
	await drive(2.64)
	check(player.drift > 0 and player.offset > -2.0, "Steering and drift")
	key(KEY_D, false)
	key(KEY_SPACE, false)
	tap(KEY_R)
	check(absf(player.offset) < 0.001, "Recover input")
	tap(KEY_ESCAPE)
	choose("restart")
	check(game.race.clock < 0.0, "Restart countdown")
	game.pilot = true
	for t in [1.4, 3.3, 5.5, 6.35, 8.2, 11.0, 13.0, 15.5, 20.0, 24.0]:
		await drive(t)
		await snap("coast_%.2f" % t)
	tap(KEY_C)
	await drive(25.0)
	await snap("high")
	tap(KEY_C)
	await drive(26.0)
	await snap("bonnet")
	tap(KEY_C)
	await drive(70.0)
	check(game.page == "results" and game.race.cars[game.seats[0]].finish > 0, "Solo finish")
	await snap("results")
	tap(KEY_ESCAPE)
	choose("garage")
	choose("model")
	choose("paint")
	check(game.prefs.model == 1 and game.prefs.paint == 1, "Garage selection")
	await snap("garage")
	choose("back")
	choose("guide")
	await snap("guide")
	tap(KEY_ESCAPE)
	choose("options")
	await snap("options")
	tap(KEY_ESCAPE)
	choose("split")
	choose("track")
	choose("paint2")
	check(game.track == 1, "Circuit selection")
	await snap("setup_split")
	choose("start")
	check(game.view.cameras.size() == 2 and game.seats.size() == 2, "Both split-screen views")
	game.pilot = false
	key(KEY_W, true)
	key(KEY_UP, true)
	await drive(2.0)
	key(KEY_W, false)
	key(KEY_UP, false)
	for i in game.seats:
		check(game.race.cars[i].speed > 18, "Split throttle input")
	game.pilot = true
	for t in [3.1, 6.2, 8.25, 11.7, 14.1]:
		await drive(t)
		await snap("split_%.2f" % t)
	tap(KEY_ESCAPE)
	choose("home")
	choose("trial")
	choose("track")
	choose("start")
	check(game.view.cameras.size() == 1 and game.race.cars.size() == 1, "Single view after split")
	game.ghost = Ghost.new(game.track, false)
	for t in [3.5, 6.4, 8.1, 10.8, 12.3, 15.1, 17.9]:
		await drive(t)
		await snap("night_%.2f" % t)
	await drive(80.0)
	check(game.page == "results" and game.ghost.new_record, "Time trial record")
	await snap("record")
	tap(KEY_ESCAPE)
	choose("lan")
	choose("driver")
	await process_frame
	check(game.ui.editor.visible and game.ui.editor.has_focus(), "Enter must leave callsign open")
	if game.ui.editor.visible:
		type_text("Jet")
		tap(KEY_ENTER)
		check(game.prefs.driver == "Jet" and not game.ui.editor.visible, "Edit callsign by keyboard")
	choose("join")
	await process_frame
	check(game.ui.editor.visible and game.ui.editor.has_focus(), "Enter must leave IP open")
	if game.ui.editor.visible:
		type_text("127.0.0.1")
		await snap("address")
		tap(KEY_ENTER)
		check(game.page == "connecting" and game.address == "127.0.0.1", "Join with typed IP")
		tap(KEY_ESCAPE)
		check(game.page == "lan" and not game.net.active, "Cancel while connecting")
	if failures == 0:
		print("PLAYTEST PASSED")
	game.quit_game(int(failures > 0))
