extends SceneTree

var failures := 0


func check(condition: bool, message: String) -> void:
	if not condition:
		failures += 1
		push_error(message)


func _initialize() -> void:
	var player := Race.profile("Test", 0, 0)
	var entries := Race.grid([player, Race.profile("Two", 1, 1)], true)
	var paints := []
	for info in entries:
		check(info.color not in paints, "Duplicate paint in two-driver starting field")
		paints.append(info.color)
	for track in Circuit.NAMES.size():
		var course := Circuit.new(track)
		check(course.center(-10.0).distance_to(course.center(course.length - 10.0)) < 0.01, "Loop seam")
		var peak := 0.0
		for d in int(course.length):
			peak = maxf(peak, absf(course.bend(d)))
		var race := Race.new(course, Race.grid([player], true), "solo", 2, 1)
		var car := race.cars[4]
		var grid_start := car.distance
		car.command.y = 1.0
		for i in 150:
			race.step()
		check(car.distance == grid_start, "False start")
		var hits := 0
		var first := 0.0
		for i in 60 * 200:
			car.command = race.autopilot(car)
			race.step()
			if car.impact > 0.47:
				hits += 1
			if car.laps_done() == 1 and first == 0.0:
				first = car.last_lap
				check(car.distance >= course.length, "Lap awarded early")
			if race.complete:
				break
		check(race.complete and car.finish > first and first > 0.0, "Did not finish")
		check(car.laps_done() == 2 and is_equal_approx(car.finish, first + car.last_lap), "Lap timing")
		check(hits <= 3, "AI repeatedly struck a wall")
		check(race.standings()[0].finish > 0.0, "Finished driver should lead")
		print("%s: %.0f m, peak bend %.4f, two laps %.2f s, impacts %d" % [
			Circuit.NAMES[track], course.length, peak, car.finish, hits])
	var trial := Race.new(Circuit.new(0), [player], "trial", 2, 1)
	trial.clock = 0.0
	var ghost := Ghost.new(0, false)
	var driver := trial.cars[0]
	driver.command = Vector4(0.0, 1.0, 0.0, 1.0)
	for i in 75:
		trial.step()
		ghost.update(trial)
	check(driver.boost < 0.12 and driver.speed > 27.0, "Boost must cost energy and add speed")
	driver.command = Vector4(0.8, 1.0, 1.0, 0.0)
	for i in 34:
		trial.step()
		ghost.update(trial)
	driver.command = Vector4.ZERO
	trial.step()
	check(driver.turbo > 0.0 and driver.boost > 0.2, "Drift release reward")
	var before := driver.distance
	trial.recover(driver)
	check(driver.distance == before and driver.offset == 0.0 and driver.speed <= 15.0, "Recovery shortcut")
	for i in 60 * 180:
		driver.command = trial.autopilot(driver)
		trial.step()
		ghost.update(trial)
		if trial.complete:
			break
	check(trial.complete and ghost.new_record and ghost.best == driver.best, "Best lap ghost")
	check(ghost.sample(10.0).x > ghost.sample(2.0).x, "Ghost playback")
	var split := Race.new(Circuit.new(0), [player, player], "split", 1, 1)
	for i in 60 * 120:
		split.cars[0].command = split.autopilot(split.cars[0])
		split.step()
		if split.complete:
			break
	check(split.complete and split.cars[1].racing() and split.grace == 0.0, "Multiplayer finish deadline")
	var pace := INF
	for difficulty in Race.LEVELS.size():
		var session := Race.new(Circuit.new(1), [player], "trial", 1, difficulty)
		for i in 60 * 90:
			session.cars[0].command = session.autopilot(session.cars[0])
			session.step()
			if session.complete:
				break
		check(session.complete and session.clock < pace, "Higher AI levels should set faster laps")
		pace = session.clock
	if failures == 0:
		print("RACE TESTS PASSED")
	quit(int(failures != 0))
