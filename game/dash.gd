class_name Dash
extends Control

const MARK := preload("res://wordmark.svg")
const INK := Color("090f26")
const CARD := Color("101933ec")
const DIM := Color("a5b8ce")
const WHITE := Color("f6fbff")
const VOLT := Color("ddff50")
const AQUA := Color("51f8dc")
const RED := Color("ff785f")
const LABELS := {
	"solo": "Circuit race", "trial": "Time trial", "split": "Split screen", "lan": "LAN multiplayer",
	"garage": "Garage", "options": "Settings", "guide": "Controls", "exit": "Quit game",
	"driver": "Callsign", "model": "Car", "paint": "Paint", "model2": "P2 car", "paint2": "P2 paint",
	"start": "Start race", "track": "Circuit", "laps": "Laps", "level": "Rivals",
	"music": "Music", "effects": "Sound FX", "camera": "Camera", "motion": "Motion FX",
	"automatic": "Auto throttle", "fullscreen": "Fullscreen", "back": "Back",
	"host": "Host a race", "join": "Join by IP", "address": "Host IP", "cancel": "Cancel",
	"launch": "Start race", "leave": "Leave session", "rematch": "Back to lobby",
	"resume": "Resume", "restart": "Race again", "change": "Race setup", "home": "Main menu"
}
const HINTS := [
	"Take on seven rivals. First across the line wins.",
	"Set a lap record and race your personal ghost.",
	"Two drivers, one display. Race the full field.",
	"Host or join a private race for 2 to 8 drivers.",
	"Choose your car, livery and callsign.",
	"Tune sound, camera, driving and display.",
	"Keyboard, gamepad and racing techniques.",
	"Close Driftglass GP."
]
const PICKERS := ["track", "laps", "level", "model", "model2", "paint", "paint2",
	"effects", "music", "camera", "motion", "automatic", "fullscreen"]
var app: Driftglass
var editor := LineEdit.new()
var back_hit := Rect2()
var _normal: Font
var _bold := FontVariation.new()
var _sport := FontVariation.new()
var _map := PackedVector2Array()
var _route := -1


func _ready() -> void:
	size = Vector2(1440, 810)
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	_normal = ThemeDB.fallback_font
	_bold.base_font = _normal
	_bold.variation_embolden = 0.95
	_sport.base_font = _normal
	_sport.variation_embolden = 1.3
	_sport.variation_transform = Transform2D(Vector2(1.0, 0.161), Vector2.DOWN, Vector2.ZERO)
	add_child(editor)
	editor.hide()
	editor.add_theme_font_size_override("font_size", 22)
	editor.add_theme_color_override("font_color", WHITE)
	editor.add_theme_color_override("caret_color", VOLT)
	editor.add_theme_color_override("selection_color", Color("345883"))
	var box := StyleBoxFlat.new()
	box.bg_color = INK
	box.border_color = VOLT
	box.set_border_width_all(2)
	box.content_margin_left = 10
	editor.add_theme_stylebox_override("normal", box)
	editor.add_theme_stylebox_override("focus", box)
	editor.text_submitted.connect(app.submit_text)


func edit_text(index: int, value: String, driver: bool) -> void:
	var r := _row_rect(index)
	editor.position = r.position + Vector2(152, 4)
	editor.size = Vector2(r.size.x - 170, r.size.y - 8)
	editor.max_length = 12 if driver else 45
	editor.placeholder_text = "Driver" if driver else "192.168.1.42"
	editor.text = value
	editor.show()
	editor.grab_focus()
	editor.select_all()


func stop_edit() -> void:
	editor.release_focus()
	editor.hide()


func reset_menu() -> void:
	back_hit = Rect2()


func _row_rect(i: int) -> Rect2:
	match app.page:
		"home": return Rect2(62, 190 + i * 60, 458, 53)
		"pause": return Rect2(467, 334 + i * 68, 506, 58)
		"guide": return Rect2(1065, 643, 247, 59)
		"results":
			var start := 720 - (app.rows.size() * 294 - 14) / 2.0
			return Rect2(start + i * 294, 682, 280, 60)
	return Rect2(62, 211 + i * 65, 518, 57)


func hit(point: Vector2) -> int:
	for i in app.rows.size():
		if _row_rect(i).has_point(point):
			return i
	return -1


func swatch(point: Vector2) -> int:
	if app.page == "garage" and point.y >= 491 and point.y <= 540 and point.x >= 66 and point.x < 554:
		return floori((point.x - 66) / 61)
	return -1


func side(point: Vector2, i: int) -> int:
	if app.rows[i] in PICKERS:
		var local := point.x - _row_rect(i).position.x
		if local > 173 and local < 273:
			return -1
	return 0


func _text(value: String, x: float, y: float, px: int, col := WHITE, face := 0, align := 0, limit := -1.0) -> void:
	var font: Font = [_normal, _bold, _sport][face]
	var w := font.get_string_size(value, HORIZONTAL_ALIGNMENT_LEFT, -1, px).x
	if limit > 0.0 and w > limit:
		px = maxi(10, floori(px * limit / w))
		w = font.get_string_size(value, HORIZONTAL_ALIGNMENT_LEFT, -1, px).x
	draw_string(font, Vector2(roundf(x - w * align * 0.5), roundf(y)), value, HORIZONTAL_ALIGNMENT_LEFT, -1, px, col)


func _plate(x: float, y: float, w: float, h: float, color: Color, slant := 10.0) -> void:
	draw_colored_polygon([Vector2(x + slant, y), Vector2(x + w, y),
		Vector2(x + w - slant, y + h), Vector2(x, y + h)], color)


func _fade(r: Rect2, a: Color, b: Color, horizontal := true) -> void:
	var p := r.position
	var pts := PackedVector2Array([p, Vector2(r.end.x, p.y), r.end, Vector2(p.x, r.end.y)])
	draw_polygon(pts, PackedColorArray([a, b, b, a] if horizontal else [a, a, b, b]))


func _arrow(x: float, y: float, sign_x: float, col: Color, scale := 1.0) -> void:
	draw_polyline([Vector2(x - 4 * sign_x * scale, y - 7 * scale), Vector2(x + 3 * sign_x * scale, y),
		Vector2(x - 4 * sign_x * scale, y + 7 * scale)], col, 2.9 * scale, true)


func _slashes(x: float, y: float, col: Color, count := 3) -> void:
	for i in count:
		_plate(x + i * 11, y, 11, 16, col, 5)


func _time(t: float) -> String:
	if t < 0:
		return "--:--.---"
	var ms := int(round(t * 1000))
	return "%d:%02d.%03d" % [ms / 60000, ms / 1000 % 60, ms % 1000]


func _draw() -> void:
	if not app.view.course:
		return
	if _route != app.track:
		_route = app.track
		_map.clear()
		var circuit := app.view.course
		for i in range(0, circuit.centers.size(), 6):
			_map.append(_map_point(circuit.centers[i], circuit.bounds))
		_map.append(_map[0])
	match app.page:
		"race":
			_race()
		"results":
			_results()
		"pause":
			_pause()
		"guide":
			_guide()
		_:
			_menu()
	if app.notice_time > 0.0:
		_plate(351, 18, 738, 50, VOLT)
		_text(app.notice, 721, 50, 20, INK, 1, 1, 690)


func _menu() -> void:
	draw_rect(Rect2(0, 0, 316, 810), INK)
	_fade(Rect2(316, 0, 491, 810), INK, Color(INK, 0))
	_fade(Rect2(0, 536, 1440, 236), Color(INK, 0), Color(INK, 0.64), false)
	_fade(Rect2(0, 0, 1440, 131), Color(INK, 0.43), Color(INK, 0), false)
	for i in 3:
		_plate(14 + i * 37, 0, 23, 810, Color(WHITE, 0.021), 182)
	if app.page == "home":
		_slashes(68, 51, VOLT)
		_text("ARCADE   /   RACING", 116, 65, 16, DIM, 1)
		draw_texture_rect(MARK, Rect2(57, 87, 573, 57.3), false)
		_plate(1156, 36, 240, 46, CARD)
		_slashes(1177, 51, Race.PAINT[app.prefs.paint], 2)
		_text(String(app.prefs.driver).to_upper(), 1370, 66, 20, WHITE, 1, 2, 161)
		_text(HINTS[app.cursor], 67, 711, 19, WHITE, 0, 0, 547)
	else:
		draw_texture_rect(MARK, Rect2(62, 50, 258, 25.8), false)
		var title: String = LABELS[app.mode] if app.page == "setup" else LABELS.get(app.page, "Lobby")
		if app.page == "connecting":
			title = "Connecting"
		_text(title.to_upper(), 57, 158, 58, WHITE, 2, 0, 584)
		if app.page == "setup":
			_track_card()
		elif app.page == "garage":
			_garage()
		elif app.page == "lan":
			_text("Direct IP   /   2 to 8 drivers   /   UDP %d" % Lan.PORT, 68, 589, 21, AQUA, 1)
			_text("Allow local network access when prompted.", 68, 626, 19, WHITE)
			_text("On the same network, enter the host's IP and join.", 68, 657, 19, DIM)
		elif app.page == "lobby":
			_lobby()
		elif app.page == "connecting":
			_text("Waiting for %s" % app.address, 69, 336, 23, AQUA, 1, 0, 490)
		elif app.page == "options":
			_text("F11 toggles fullscreen at any time.", 66, 714, 18, DIM)
	for i in app.rows.size():
		_button(i)
	if app.page not in ["lobby", "connecting"]:
		var car := app.view.vehicles[0]
		_plate(1083, 687, 312, 49, CARD, 12)
		_plate(1105, 702, 27, 18, car.paint, 6)
		_text("%s   /   %s" % [Race.CHASSIS[car.model].to_upper(), Race.TRAITS[car.model].to_upper()],
			1364, 718, 17, WHITE, 1, 2, 215)
	_footer()


func _value(id: String) -> String:
	var p := app.prefs
	match id:
		"track": return Circuit.NAMES[app.track]
		"level": return Race.LEVELS[app.level]
		"laps": return str(app.laps)
		"model", "model2": return Race.CHASSIS[p[id]]
		"paint", "paint2": return Race.COLORS[p[id]]
		"driver": return p.driver
		"address": return "Enter IP" if app.address.is_empty() else app.address
		"music", "effects": return "%d%%" % (p[id] * 10)
		"camera": return RaceView.CAMERAS[p.camera]
		"motion": return "Full" if p.motion else "Reduced"
		"automatic", "fullscreen": return "On" if p[id] else "Off"
	return ""


func _button(i: int) -> void:
	var key: String = app.rows[i]
	var r := _row_rect(i)
	var x := r.position.x
	var y := r.position.y
	var w := r.size.x
	var h := r.size.y
	var active := app.cursor == i
	var col := INK if active else WHITE
	var accent := INK if active else AQUA
	var label: String = LABELS[key]
	if app.page == "pause" and key == "restart":
		label = "Restart race"
	var value := _value(key)
	_plate(x, y, w, h, VOLT if active else Color("16223de8"), 13)
	if active:
		_plate(x - 11, y, 18, h, VOLT, 13)
	var baseline := y + h * 0.5 + 8.0
	if app.page == "home":
		_text("0%d" % (i + 1), x + 27, baseline - 1, 16, INK if active else DIM, 1)
		_text(label.to_upper(), x + 76, baseline, 24, col, 2)
	elif app.page == "results":
		_text(label.to_upper(), x + w * 0.5, baseline, 22, col, 2, 1)
		return
	else:
		_text(label.to_upper(), x + 29, baseline, 22, col, 2, 0, 205 if value else w - 90)
	if key in PICKERS:
		_arrow(x + 248, y + h * 0.5, -1, accent)
		_arrow(x + w - 34, y + h * 0.5, 1, accent)
		_text(value, x + 364, baseline - 1, 21, col, 1, 1, w - 316)
	elif value:
		_text(value, x + w - 38, baseline - 1, 20, accent, 1, 2, 272)
	elif active:
		_arrow(x + w - 42, y + h * 0.5, 1, INK)
		_arrow(x + w - 32, y + h * 0.5, 1, INK)


func _footer() -> void:
	draw_rect(Rect2(0, 757, 1440, 53), INK)
	var pad := app.using_pad
	if editor.visible:
		_text("ENTER   APPLY         ESC   CANCEL", 64, 790, 16, AQUA, 1)
		return
	if app.page != "home":
		back_hit = Rect2(1241, 757, 199, 53)
		_text("B   BACK" if pad else "ESC   BACK", 1374, 790, 16, WHITE, 1, 2)
	else:
		_text("V " + Driftglass.VERSION, 1374, 790, 15, DIM, 1, 2)
	_text("D-PAD" if pad else "ARROWS", 65, 790, 16, AQUA, 1)
	_text("Navigate", 150, 790, 16, WHITE)
	_text("A" if pad else "ENTER", 274, 790, 16, AQUA, 1)
	_text("Select", 349 if not pad else 307, 790, 16, WHITE)
	if app.page in ["setup", "garage", "options", "lobby"]:
		_text("LEFT / RIGHT", 460, 790, 16, AQUA, 1)
		_text("Change", 591, 790, 16, WHITE)


func _track_card() -> void:
	_plate(753, 44, 637, 190, CARD, 34)
	_map_at(Vector2(884, 138), 143, false)
	_text("0%d    /    %s" % [app.track + 1, Circuit.REGIONS[app.track]], 1012, 94, 16, AQUA, 1)
	_text(Circuit.NAMES[app.track].to_upper(), 1008, 138, 33, WHITE, 2, 0, 331)
	_text("%.2f KM     /     %d SECTORS" % [app.view.course.length / 1000.0, Circuit.GATES],
		1012, 181, 17, DIM, 1)
	_plate(1045, 240, 311, 37, CARD)
	_text("OST    /    " + Synth.SONGS[app.track].to_upper(), 1197, 265, 15, WHITE, 1, 1)
	_text(Circuit.HINTS[app.track], 69, 682, 19, WHITE, 0, 0, 502)
	var record := app.records[app.track]
	var best := _time(record) if record > 0.0 else "No lap recorded"
	_text("TIME TRIAL BEST     " + best, 69, 716, 18, AQUA, 1)


func _garage() -> void:
	var model: int = app.prefs.model
	for i in Race.PAINT.size():
		var x := 70 + 61 * i
		if app.prefs.paint == i:
			_plate(x - 4, 491, 61, 49, WHITE)
		_plate(x, 495, 53, 41, Race.PAINT[i])
	_text("TOP SPEED", 69, 602, 16, DIM, 1)
	_text("%d KM/H" % roundi(Race.SPEED[model] * 3.6), 68, 646, 31, WHITE, 2)
	_text("HANDLING", 338, 602, 16, DIM, 1)
	_text(["Neutral", "Stable", "Nimble"][model], 337, 646, 31, WHITE, 2)
	_text("Tune the second car in Split screen.", 68, 712, 18, DIM)


func _lobby() -> void:
	var host := app.net.hosting
	draw_rect(Rect2(700, 108, 670, 575), Color("0b122bec"))
	_text("STARTING GRID", 733, 162, 31, WHITE, 2)
	_text("%d  /  %d" % [app.net.roster.size(), Race.MAX_DRIVERS], 1322, 162, 25, VOLT, 2, 2)
	for i in app.net.roster.size():
		var entry: Dictionary = app.net.roster[i]
		var y := 207 + i * 53
		draw_rect(Rect2(734, y - 18, 592, 42), Color(WHITE, 0.064))
		_plate(751, y - 8, 24, 23, Race.PAINT[entry.color], 6)
		_text(entry.name, 799, y + 11, 21, WHITE, 1, 0, 223)
		_text(Race.CHASSIS[entry.model], 1046, y + 11, 19, DIM)
		if entry.peer == multiplayer.get_unique_id() or i == 0:
			_text("HOST" if i == 0 else "YOU", 1306, y + 10, 16, AQUA, 1, 2)
	_text("%s   /   %d LAP%s" % [Circuit.NAMES[app.track].to_upper(), app.laps, "" if app.laps == 1 else "S"],
		735, 650, 19, WHITE, 1)
	_text("HOST ADDRESS" if host else "CONNECTED TO", 71, 546, 18, DIM, 1)
	_text(app.local_ips if host else app.address, 70, 587, 30, AQUA, 2, 0, 532)
	_text("Share your LAN IP with friends." if host else "Waiting for the host to start.", 71, 633, 20, WHITE)


func _guide() -> void:
	draw_rect(Rect2(0, 0, 1440, 810), Color(INK, 0.95))
	_text("DRIVING GUIDE", 112, 103, 49, WHITE, 2)
	var data := [
		["ACTION", "DRIVER 1", "DRIVER 2", "GAMEPAD"],
		["Steer", "A / D", "Left / Right", "Left stick"],
		["Throttle / Brake", "W / S", "Up / Down", "RT / LT"],
		["Drift", "Space", "Comma", "A"],
		["Boost", "Shift", "Period", "X"],
		["Camera", "C", "M", "Y"],
		["Recover", "R", "Slash", "B"],
		["Pause / Menu", "Esc or P", "Esc or P", "Start"]
	]
	for i in data.size():
		var y := 166 + i * 45
		if i % 2:
			draw_rect(Rect2(108, y - 31, 1199, 44), Color(WHITE, 0.059))
		for j in 4:
			_text(data[i][j], 134 + j * 298, y, 20 if i else 17, AQUA if i == 0 else WHITE, 1 if j == 0 or i == 0 else 0)
	_text("HOLD A DRIFT", 114, 554, 20, VOLT, 1)
	_text("Steer at speed and hold drift for half a second. Release for a kick.", 342, 554, 20)
	_text("BUILD BOOST", 114, 592, 20, VOLT, 1)
	_text("Follow closely, slide through turns or hit cyan pads. Spend it on straights.", 342, 592, 20)
	_text("RACE CLEAN", 114, 630, 20, VOLT, 1)
	_text("Avoid the shoulders. Recover centers your car but costs speed.", 342, 630, 20)
	_text("Arrows also work in solo. Pads are assigned in connection order. LAN races never pause.", 115, 685, 17, DIM)
	_button(0)
	_footer()


func _pause() -> void:
	draw_rect(Rect2(0, 0, 1440, 810), Color(INK, 0.79))
	_text("RACE MENU" if app.net.active else "PAUSED", 720, 247, 64, WHITE, 2, 1)
	_text("The field is still racing." if app.net.active else Circuit.NAMES[app.track], 720, 292, 22, AQUA, 1, 1)
	for i in app.rows.size():
		_button(i)
	_footer()


func _results() -> void:
	draw_rect(Rect2(0, 0, 1440, 810), Color(INK, 0.902))
	var order := app.race.standings()
	var trial := app.mode == "trial"
	var winner := "NEW RECORD" if trial and app.ghost.new_record else "FINISH"
	_text(winner, 180, 106, 58, VOLT, 2)
	_text(Circuit.NAMES[app.track].to_upper(), 1260, 79, 26, WHITE, 2, 2)
	_text("%s    /    %d LAP%s" % [LABELS[app.mode].to_upper(), app.laps, "" if app.laps == 1 else "S"],
		1260, 109, 16, DIM, 1, 2)
	for i in 4:
		_text(["POS", "DRIVER", "BEST LAP", "RACE TIME"][i], [199, 334, 806, 1069][i], 173, 17, AQUA, 1)
	for i in order.size():
		var car := order[i]
		var own := car.slot in app.seats
		var y := 186 + i * 55
		_plate(180, y, 1083, 50, Color(VOLT, 0.94) if own else Color(WHITE, 0.071))
		var col := INK if own else WHITE
		_text("%02d" % (i + 1), 202, y + 35, 26, col, 2)
		_plate(275, y + 12, 32, 25, Race.PAINT[car.color], 7)
		_text(car.name, 333, y + 34, 23, col, 1, 0, 265)
		_text(Race.CHASSIS[car.model], 613, y + 34, 20, col)
		_text(_time(car.best) if car.best > 0.0 else "—", 806, y + 34, 22, col, 1)
		var status := "DNF" if car.retired or app.race.grace == 0 else "+%d m" % maxi(1, roundi(app.laps * app.view.course.length - car.distance))
		_text(_time(car.finish) if car.finish > 0.0 else status, 1069, y + 34, 22, col, 1)
	if trial:
		_text("PERSONAL BEST", 720, 385, 21, DIM, 1, 1)
		_text(_time(app.records[app.track]), 720, 473, 75, WHITE, 2, 1)
		_text("Chase the translucent ghost on your next run.", 720, 537, 22, AQUA, 0, 1)
	elif app.net.active and not app.net.hosting:
		_text("Waiting for the host to return to the lobby.", 720, 649, 20, DIM, 1, 1)
	for i in app.rows.size():
		_button(i)
	_footer()


func _map_point(p: Vector3, bounds: Rect2) -> Vector2:
	return (Vector2(p.x, p.z) - bounds.get_center()) / maxf(bounds.size.x, bounds.size.y)


func _map_at(center: Vector2, diameter: float, racing: bool, player := -1) -> void:
	var line := PackedVector2Array()
	for p in _map:
		line.append(p * diameter + center)
	draw_polyline(line, INK, 8.0, true)
	draw_polyline(line, Color("b6cce2"), 3.7, true)
	draw_rect(Rect2(line[0] - Vector2(6, 2), Vector2(12, 4)), WHITE)
	if not racing:
		draw_circle(line[0], 6, VOLT, true, -1, true)
		return
	var track := app.view.course
	for car in app.race.cars:
		if car.slot != player and not car.retired:
			var p := _map_point(track.center(car.distance), track.bounds) * diameter + center
			draw_circle(p, 5.8, INK, true, -1, true)
			draw_circle(p, 4.4, Race.PAINT[car.color], true, -1, true)
	var car := app.race.cars[player]
	var point := _map_point(track.center(car.distance), track.bounds) * diameter + center
	draw_circle(point, 8.1, INK, true, -1, true)
	draw_circle(point, 6.45, WHITE, true, -1, true)
	draw_circle(point, 4.68, Race.PAINT[car.color], true, -1, true)


func _race() -> void:
	var split := app.seats.size() == 2
	var order := app.race.standings()
	var w := 720.0 if split else 1440.0
	for i in app.seats.size():
		var car := app.race.cars[app.seats[i]]
		draw_set_transform(Vector2(w * i, 0))
		if app.prefs.motion and car.boosting:
			_speed_lines(w, app.race.clock)
		_driver_hud(i, car, order.find(car) + 1, w, split)
	draw_set_transform(Vector2.ZERO)
	if split:
		draw_rect(Rect2(717, 0, 6, 810), INK)
	if app.net.loading:
		_plate(486, 272, 468, 68, CARD)
		_text("WAITING FOR DRIVERS", 720, 317, 28, WHITE, 2, 1)
	elif app.race.clock < 0.82:
		var count := ceili(-app.race.clock)
		var value := "GO" if count <= 0 else str(mini(3, count))
		_plate(642, 169, 156, 103, VOLT if count <= 0 else CARD, 22)
		_text(value, 718, 249, 78 if count > 0 else 68, WHITE if count > 0 else INK, 2, 1)
	elif app.race.grace >= 0.0:
		_plate(606, 20, 228, 52, CARD)
		_text("FINISH    %02ds" % ceili(app.race.grace), 720, 54, 22, VOLT, 1, 1)


func _driver_hud(index: int, car: Race.Car, position_no: int, w: float, split: bool) -> void:
	var race := app.race
	var trial := app.mode == "trial"
	var lap := mini(race.laps, car.laps_done() + 1)
	var accent := VOLT if index == 0 else AQUA
	var x := 24.0 if split else 35.0
	if app.net.active:
		_nameplates(car)
	_fade(Rect2(0, 0, w, 143), Color(INK, 0.47), Color(INK, 0), false)
	_fade(Rect2(0, 637, w, 173), Color(INK, 0.0), Color(INK, 0.48), false)
	if not trial:
		_plate(x, 26, 149, 63, accent, 13)
		_text("%d" % position_no, x + 20, 74, 46, INK, 2)
		_text("/ %d" % race.cars.size(), x + 56, 72, 24, INK, 2)
		_text("POS", x + 102, 63, 15, INK, 1)
	var lx := x if trial else x + 150
	_plate(lx, 26, 147, 63, CARD, 13)
	_text("LAP", lx + 24, 63, 16, DIM, 1)
	_text("%d / %d" % [lap, race.laps], lx + 68, 68, 25, WHITE, 2)
	var elapsed := maxf(race.clock - car.lap_start, 0)
	_plate(x - 5, 97, 216, 41, CARD, 9)
	_text("LAP", x + 13, 124, 14, AQUA, 1)
	_text(_time(elapsed), x + 191, 125, 21, WHITE, 1, 2)
	if trial:
		_plate(x - 5, 144, 216, 41, CARD, 9)
		_text("BEST", x + 13, 171, 14, VOLT, 1)
		_text(_time(app.ghost.best if app.ghost.best > 0 else -1), x + 191, 172, 21, WHITE, 1, 2)
	var map_size := 108.0 if split else 141.0
	var cx := w - (92.0 if split else 135.0)
	_plate(cx - map_size * 0.72, 24, map_size * 1.44, map_size + 46, Color(INK, 0.79), 18)
	_map_at(Vector2(cx, 39 + map_size * 0.5), map_size, true, car.slot)
	var sector := (car.next_gate - 1) % Circuit.GATES + 1
	_text("SECTOR  %d / %d" % [sector, Circuit.GATES], cx - 6, 60 + map_size, 13, DIM, 1, 1)
	_speedometer(w, car, accent, split)
	if split:
		_plate(19, 734, 121, 43, accent)
		_text("P%d" % (index + 1), 44, 764, 23, INK, 2)
		_plate(90, 748, 26, 16, INK, 6)
		_plate(93, 750, 20, 12, Race.PAINT[car.color], 5)
	else:
		_plate(28, 732, 281, 45, CARD)
		_slashes(50, 747, accent, 2)
		_text(Circuit.NAMES[app.track].to_upper(), 84, 761, 17, WHITE, 2)
	if car.finish > 0.0:
		_plate(w * 0.5 - 157, 342, 314, 65, CARD)
		_text("FINISH   " + _time(car.finish), w * 0.5, 385, 25, accent, 2, 1)
	elif race.clock <= 0.0:
		var hint := "WASD    /    SPACE   DRIFT    /    SHIFT   BOOST"
		if index == 1:
			hint = "ARROWS    /    ,   DRIFT    /    .   BOOST"
		if index < app.pads.size() and app.using_pad:
			hint = "RT   GAS    /    A   DRIFT    /    X   BOOST"
		var width := 393.0 if split else 486.0
		_plate((w - width) * 0.5, 301, width, 42, CARD)
		_text(hint, w * 0.5, 328, 16 if split else 18, WHITE, 1, 1, width - 34)
	elif car.impact > 0.0:
		_message(w, "RAIL HIT", RED)
	elif car.recovery > 1.1:
		_message(w, "RECOVERED", WHITE)
	elif car.drift > 0.1:
		_message(w, ("DRIFT  +  " if car.drift > 0.48 else "DRIFT   ") + "%.1fs" % car.drift, AQUA)
	elif car.flash > 0.0:
		_message(w, "CHARGE PAD", AQUA)
	elif car.last_lap > 0.0 and elapsed < 2.34:
		_message(w, "LAP   " + _time(car.last_lap), accent)
	elif car.drafting:
		_message(w, "SLIPSTREAM", WHITE)
	elif car.boosting:
		_message(w, "OVERDRIVE", AQUA)


func _nameplates(player: Race.Car) -> void:
	var camera := app.view.cameras[0]
	var used: Array[Rect2] = []
	for car in app.race.cars:
		var gap := fposmod(car.distance - player.distance, app.view.course.length)
		if car == player or car.retired or gap < 1.0 or gap > 45.0:
			continue
		var world := app.view.vehicles[car.slot].position + Vector3.UP * 2.26
		if camera.is_position_behind(world):
			continue
		var p := camera.unproject_position(world)
		var plate := Rect2(p - Vector2(62, 24), Vector2(124, 26))
		while used.any(func(other: Rect2) -> bool: return plate.intersects(other)):
			plate.position.y -= 29.0
		if plate.position.y < 202.0:
			continue
		used.append(plate)
		_plate(plate.position.x, plate.position.y, 124, 26, CARD, 6)
		_plate(plate.position.x + 7, plate.position.y + 6, 12, 14, Race.PAINT[car.color], 4)
		_text(car.name, p.x + 6, plate.position.y + 19, 15, WHITE, 1, 1, 90)


func _message(w: float, text: String, col: Color) -> void:
	_plate(w * 0.5 - 114, 158, 228, 43, CARD)
	_text(text, w * 0.5, 188, 20, col, 2, 1)


func _speedometer(w: float, car: Race.Car, accent: Color, split: bool) -> void:
	var x := w - (248 if split else 301)
	var width := 221.0 if split else 263.0
	var color := AQUA if car.boosting else accent
	_plate(x, 660, width, 115, Color(INK, 0.89), 24)
	_text("%03d" % roundi(car.speed * 3.6), x + 29, 729, 57 if split else 66, WHITE, 2)
	_text("KM/H", x + width - 29, 724, 15, DIM, 1, 2)
	_text("BOOST", x + 20, 761, 13, color, 1)
	var bar := (width - 107) / 10.0
	for i in 10:
		var hot := clampf(car.boost * 10 - i, 0, 1)
		_plate(x + 80 + i * bar, 748, bar + 1, 14, Color("334059").lerp(color, hot), 4)
	if car.boosting:
		_plate(x + 22, 654, width - 21, 6, AQUA, 3)


func _speed_lines(w: float, time: float) -> void:
	var center := Vector2(w * 0.5, 301)
	for i in 36:
		var alpha := fposmod(time * 2.8 + i * 0.618, 1.0)
		var dir := Vector2.from_angle(i * 2.4) * Vector2(w * 0.54, 467)
		var a := center + dir * (0.55 + alpha * 0.52)
		draw_line(a, a + dir * 0.147, Color(AQUA, 0.31 * sin(alpha * PI)), 1.3 + alpha * 1.8, true)
