class_name Race
extends RefCounted

const MAX_DRIVERS := 8
const CHASSIS := ["Vela", "Kestrel", "Pulse"]
const TRAITS := ["Balanced", "Top speed", "Agility"]
const SPEED := [71.0, 75.0, 68.5]
const AGILITY := [1.0, 0.89, 1.13]
const PAINT := [
	Color("d9ff42"), Color("fc493e"), Color("30e8eb"), Color("ae82ff"),
	Color("ff9436"), Color("eff9ff"), Color("f74eaa"), Color("448aff")
]
const COLORS := ["Volt", "Flare", "Glacier", "Iris", "Mango", "Pearl", "Guava", "Cobalt"]
const RIVALS := ["SOL", "KAI", "NOVA", "LOU", "RIO", "ASH", "SKYE"]
const LEVELS := ["Cruise", "Sport", "Pro"]
const COUNTDOWN := 3.35
const GRACE := 30.0
const TICK := 1.0 / 60.0

class Car:
	var name: String
	var model: int
	var color: int
	var peer: int
	var bot: bool
	var slot: int
	var distance := 0.0
	var offset := 0.0
	var speed := 0.0
	var angle := 0.0
	var steer := 0.0
	var boost := 0.5
	var drift := 0.0
	var turbo := 0.0
	var flash := 0.0
	var impact := 0.0
	var recovery := 0.0
	var braking := false
	var boosting := false
	var drafting := false
	var next_gate := 1
	var next_pad := 0
	var lap_start := 0.0
	var last_lap := 0.0
	var best := 0.0
	var finish := 0.0
	var retired := false
	var command := Vector4.ZERO

	func _init(info: Dictionary, seat: int, trial: bool) -> void:
		name = info.name
		model = info.model
		color = info.color
		peer = info.peer
		bot = peer < 0
		slot = seat
		if not trial:
			distance = -5.0 - 5.5 * seat
			offset = -2.6 if seat % 2 == 0 else 2.6

	func laps_done() -> int:
		return floori((next_gate - 1) / float(Circuit.GATES))

	func racing() -> bool:
		return finish == 0.0 and not retired

	func visual_angle() -> float:
		return angle + steer * (0.045 + minf(1.0, drift * 3.0) * 0.28)


var circuit: Circuit
var laps: int
var level: int
var mode: String
var cars: Array[Car] = []
var clock := -COUNTDOWN
var grace := -1.0
var complete := false
var tick := 0


static func profile(driver: String, model: int, color: int, peer := 0) -> Dictionary:
	return {"name": driver, "model": model, "color": color, "peer": peer}


static func grid(players: Array, with_bots: bool) -> Array:
	var entries := players.duplicate()
	if with_bots:
		var colors := range(PAINT.size())
		for player in players:
			colors.erase(player.color)
		for i in MAX_DRIVERS - players.size():
			var rival := profile(RIVALS[i], (i + 1) % 3, colors[(i + 2) % colors.size()], -1)
			entries.insert(i if i < 4 else entries.size(), rival)
	return entries


func _init(track: Circuit, entries: Array, race_mode: String, rounds: int, difficulty: int) -> void:
	circuit = track
	laps = rounds
	level = difficulty
	mode = race_mode
	for entry in entries:
		cars.append(Car.new(entry, cars.size(), mode == "trial"))


func standings() -> Array[Car]:
	var order := cars.duplicate()
	order.sort_custom(func(a: Car, b: Car) -> bool:
		if a.retired != b.retired:
			return b.retired
		if a.finish > 0.0 and b.finish > 0.0:
			return a.finish < b.finish
		return a.distance > b.distance)
	return order


func recover(car: Car) -> void:
	if car.racing() and clock > 0.0 and car.recovery <= 0.0:
		car.recovery = 2.0
		car.angle = 0.0
		car.steer = 0.0
		car.offset = 0.0
		car.speed = minf(15.0, car.speed)
		car.turbo = 0.0
		car.drift = 0.0


func step() -> void:
	if complete:
		return
	tick += 1
	clock += TICK
	if clock <= 0.0:
		return
	var remaining := 0
	for car in cars:
		if car.racing():
			if car.bot:
				car.command = autopilot(car)
			_drive(car)
			if not car.bot:
				if car.racing():
					remaining += 1
				elif grace < 0.0:
					grace = GRACE
		elif not car.retired:
			car.speed = move_toward(car.speed, 0.0, TICK * 20.0)
			car.angle = move_toward(car.angle, 0.0, TICK)
			car.distance += car.speed * TICK
			car.boosting = false
			car.drift = 0.0
			car.steer = 0.0
	_contacts()
	if grace >= 0.0:
		grace = maxf(0.0, grace - TICK)
	complete = remaining == 0 or grace == 0.0


func _drive(car: Car) -> void:
	var cmd := car.command
	car.steer = move_toward(car.steer, cmd.x, TICK * (6.5 if car.bot else 4.7))
	car.braking = cmd.y < -0.1
	car.drafting = false
	for other in cars:
		if other == car or not other.racing():
			continue
		var gap := fposmod(other.distance - car.distance, circuit.length)
		if gap > 4.6 and gap < 21.0 and absf(car.offset - other.offset) < 1.85 and car.speed > 24.0:
			car.drafting = true
			break
	car.flash = maxf(0.0, car.flash - TICK)
	car.impact = maxf(0.0, car.impact - TICK)
	car.recovery = maxf(0.0, car.recovery - TICK)
	car.turbo = maxf(0.0, car.turbo - TICK)
	var sliding := cmd.z > 0.5 and absf(car.steer) > 0.26 and car.speed > 17.0
	if sliding:
		car.drift += TICK
	else:
		if car.drift >= 0.48:
			car.turbo = maxf(car.turbo, minf(1.3, 0.28 + car.drift * 0.37))
		car.drift = 0.0
	var spending := cmd.w > 0.5 and car.boost > 0.0 and not sliding and not car.braking
	car.boosting = (spending or car.turbo > 0.0) and not car.braking
	if spending:
		car.boost = maxf(0.0, car.boost - TICK * 0.32)
	elif cmd.w < 0.5 or sliding:
		var charge := (0.34 if sliding else 0.015) + (0.11 if car.drafting else 0.0)
		car.boost = minf(1.0, car.boost + TICK * charge)
	var top: float = SPEED[car.model]
	var accel: float = cmd.y * (17.0 - car.speed / top * 13.5) * AGILITY[car.model] - 2.0
	if car.braking:
		accel = 31.0 * cmd.y
	elif car.boosting:
		accel = 26.0
		top += 22.0
	elif sliding:
		accel -= 8.0
	if car.drafting:
		top += 3.5
		accel += 3.0
	if absf(car.offset) > Circuit.WIDTH - 0.2:
		accel -= 16.0
	if car.speed > top:
		accel = minf(accel, -12.0)
	car.speed = maxf(0.0, car.speed + TICK * accel)

	# Integrate road-relative heading. The bend term is inertia in the turning frame.
	var bend := circuit.bend(car.distance)
	var yaw := car.steer * _steering_power(car) * (1.36 if sliding else 1.0)
	var friction := 3.15 if sliding else 4.9
	car.angle += TICK * (yaw - bend * car.speed * 0.78 - friction * car.angle)
	car.angle = clampf(car.angle, -0.61, 0.61)
	car.offset += car.speed * sin(car.angle) * TICK
	var rail := Circuit.WIDTH + 0.88
	if absf(car.offset) >= rail:
		var sign_x := signf(car.offset)
		car.offset = sign_x * (rail - 0.12)
		if car.impact <= 0.0:
			car.speed *= 0.72
			car.impact = 0.48
		car.angle = -sign_x * 0.15
		car.turbo = 0.0

	var old := car.distance
	car.distance += car.speed * cos(car.angle) * TICK / clampf(1.0 - bend * car.offset, 0.74, 1.3)
	var pad := car.next_pad % Circuit.GATES
	var line := circuit.pad_distance(pad) + floorf(car.next_pad / float(Circuit.GATES)) * circuit.length
	if car.distance >= line:
		car.next_pad += 1
		if absf(car.offset - circuit.pad_lane(pad)) < 2.25:
			car.turbo = 0.85
			car.flash = 1.0
			car.boost = minf(1.0, car.boost + 0.27)
	var gate := car.next_gate * circuit.length / Circuit.GATES
	if car.distance >= gate:
		car.next_gate += 1
		if (car.next_gate - 1) % Circuit.GATES == 0:
			var crossing := clock - TICK * (car.distance - gate) / (car.distance - old)
			car.last_lap = crossing - car.lap_start
			car.lap_start = crossing
			if car.best == 0.0 or car.last_lap < car.best:
				car.best = car.last_lap
			if car.laps_done() == laps:
				car.finish = crossing


func _steering_power(car: Car) -> float:
	return AGILITY[car.model] * minf(1.0, car.speed / 12.0) * (1.56 - car.speed * 0.005)


func _contacts() -> void:
	var half := circuit.length * 0.5
	for i in cars.size():
		var a := cars[i]
		if not a.racing() or a.recovery > 1.4:
			continue
		for j in range(i + 1, cars.size()):
			var b := cars[j]
			if not b.racing() or b.recovery > 1.4:
				continue
			var gap := wrapf(a.distance - b.distance, -half, half)
			var overlap := 2.19 - absf(a.offset - b.offset)
			if absf(gap) >= 4.52 or overlap <= 0.0:
				continue
			var lead := a if gap >= 0.0 else b
			var tail := b if gap >= 0.0 else a
			if absf(gap) > 3.3 and tail.speed > lead.speed:
				var transfer := minf(7.0, (tail.speed - lead.speed) * 0.32)
				tail.speed = maxf(0.0, lead.speed - 1.2)
				lead.speed += transfer
			var side := 1.0 if a.offset > b.offset else -1.0
			var push := minf(0.15, overlap * 0.51)
			a.offset = clampf(a.offset + side * push, -9.84, 9.84)
			b.offset = clampf(b.offset - side * push, -9.84, 9.84)


func autopilot(car: Car) -> Vector4:
	var look := 4.0 + car.speed * 0.18
	var curve := circuit.bend(car.distance + look)
	var worst := 0.0
	for ahead in [12.0, 30.0, 57.0, 80.0]:
		worst = maxf(worst, absf(circuit.bend(car.distance + ahead)))
	var lane := (float((car.slot * 5) % 7) - 3.0) * 1.45
	lane += sin(car.distance * 0.023 + car.slot * 3.7) * 1.2
	for other in cars:
		var gap := fposmod(other.distance - car.distance, circuit.length)
		if other != car and other.racing() and gap > 0.0 and gap < 19.0 and absf(other.offset - lane) < 2.8:
			lane = other.offset + (3.7 if other.offset < 0.0 else -3.7)
	lane = clampf(lane, -6.7, 6.7)
	var heading := clampf((lane - car.offset) / (car.speed * 0.44 + 4.0), -0.32, 0.32)
	var torque := 4.9 * heading + 1.8 * (heading - car.angle) + curve * car.speed * 0.78
	var steer := clampf(torque / maxf(0.1, _steering_power(car)), -1.0, 1.0)
	var pace: float = [0.71, 0.865, 1.0][level] - 0.012 * (car.slot % 4)
	var target := minf(SPEED[car.model], sqrt(66.0 / maxf(0.001, worst))) * pace
	var fire := level > 0 and worst < 0.006 and car.boost > 0.25 and car.speed > 32.0
	var throttle := clampf((target - car.speed + 0.8) * 0.4, -1.0, 1.0)
	return Vector4(steer, 1.0 if fire else throttle, 0.0, float(fire))
