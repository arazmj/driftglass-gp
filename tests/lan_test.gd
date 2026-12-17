extends SceneTree

# Run twice, once as the host and once as a client. No simulated transport.
class Driver extends Driftglass:
	func controls(player: int) -> Vector4:
		return race.autopilot(race.cars[seats[player]])

	func _load_prefs() -> void:
		pass


var game := Driver.new()
var host := "--host" in OS.get_cmdline_user_args()
var full := "--full" in OS.get_cmdline_user_args()


func _initialize() -> void:
	play.call_deferred()


func check(condition: bool, message: String) -> void:
	if not condition:
		push_error(message)
		quit(1)


func choose(key: String) -> void:
	var index := game.rows.find(key)
	check(index != -1, "No action: " + key)
	game.select(index)
	game.activate()


func wait_page(page: String) -> void:
	var start := Time.get_ticks_msec()
	while game.page != page:
		if Time.get_ticks_msec() - start > (70000 if page == "results" else 12000):
			check(false, "Timed out waiting for %s from %s" % [page, game.page])
			return
		await process_frame


func pair() -> void:
	if host:
		choose("host")
		check(game.net.hosting, "Cannot host on UDP %d" % Lan.PORT)
		print("LISTENING")
		while game.net.roster.size() < (Race.MAX_DRIVERS if full else 2):
			await process_frame
	else:
		game.address = "127.0.0.1"
		choose("join")
		# The lobby update and grid load may both arrive in one network poll.
		while game.net.connecting:
			await process_frame
		check(game.page in ["lobby", "race"], "Did not join host")
	if not full:
		check(game.net.roster.size() == 2 and game.net.roster[1].name == "Guest", "Lobby registration")


func play() -> void:
	game.name = "Driftglass"
	if not host:
		root.add_child(Node.new())
	root.add_child(game)
	game.prefs.driver = "Host" if host else "Guest"
	game.prefs.paint = 0 if host else 2
	choose("lan")
	await pair()
	if host:
		choose("track")
		game.select(game.rows.find("laps"))
		game.activate(-1)
		choose("launch")
	await wait_page("race")
	print("GRID READY")
	if full:
		await capacity()
		return
	check(game.track == 1 and game.race.laps == 1 and game.seats[0] == (0 if host else 1), "Race configuration")
	while game.page == "race" and game.race.clock < 4.0:
		await process_frame
	check(game.race and game.race.cars[1].distance > 30.0, "No movement from client inputs")
	print("DRIVING")
	if DisplayServer.get_name() != "headless":
		RenderingServer.force_draw()
		var path := ProjectSettings.globalize_path("res://../.build/lan.png")
		check(root.get_texture().get_image().save_png(path) == OK, "Saving a LAN frame")
	await wait_page("results")
	var order := game.race.standings()
	check(order[0].finish > 0 and order[1].finish > 0, "Expected both drivers to finish")
	print("RESULT ", order[0].name, " ", "%.2f / %.2f" % [order[0].finish, order[1].finish])
	if host:
		await create_timer(0.75).timeout
		choose("rematch")
	await wait_page("lobby")
	if host:
		await create_timer(0.4).timeout
		choose("launch")
	await wait_page("race")
	print("REMATCH")
	check(game.race.clock < 0.0, "Rematch did not reset the race")
	while game.race.clock < 0.5:
		await process_frame
	if host:
		while not game.race.cars[1].retired:
			await process_frame
		check(game.net.roster.size() == 1, "Disconnected driver remained in lobby")
	game.back()
	choose("leave")
	check(game.page == "lan" and not game.net.active, "Returning from a live session")
	if not host:
		await create_timer(1.3).timeout
	await pair()
	if host:
		await create_timer(0.5).timeout
		choose("leave")
	else:
		await wait_page("lan")
		check(not game.net.active and game.notice.contains("disconnected"), "Host loss notification")
	print("LAN HOST PASSED" if host else "LAN CLIENT PASSED")
	game.quit_game()


func capacity() -> void:
	check(game.race.cars.size() == 8, "Expected a full grid")
	var paints := []
	var names := []
	while game.race.clock < 2.0:
		await process_frame
	for car in game.race.cars:
		check(not car.retired and car.speed > 0.0, "Missing peer controls")
		check(car.color not in paints and car.name not in names, "Duplicate livery or name")
		paints.append(car.color)
		names.append(car.name)
	print("SEAT ", game.seats[0])
	if host:
		await create_timer(0.72).timeout
		game.net.close()
	else:
		await wait_page("lan")
	print("FULL GRID PASSED")
	game.quit_game()
