class_name Scenery
extends Node3D

const SKY := preload("res://sky.gdshader")
const WATER := preload("res://sea.gdshader")
const INK := Color("14213d")
const WHITE := Color("fff9ed")
const VOLT := Color("dfff48")
const CYAN := Color("47ffe5")
const CORAL := Color("fc594d")
const NIGHT := Color("ff479b")
const DECK := [Color("464860"), Color("534855"), Color("272843")]
const ACCENT := [CORAL, Color("ffba37"), NIGHT]
const RAIL := [Color("22768a"), Color("954e43"), Color("353058")]
const TREAD := [0.0, 0.54, 1.02, 1.61, 3.72, 4.96, 5.47, 6.4, 7.0, 7.59, 8.29, 8.77]
const WEAR := [0.0, 0.01, 0.063, 0.0, 0.0, 0.058, 0.027, 0.0, 0.055, 0.0, 0.033, 0.23]

var track: Circuit
var zone: int
var _rng := RandomNumberGenerator.new()
var _rotors: Array[Node3D] = []


func _init(course: Circuit) -> void:
	track = course
	zone = track.index
	_rng.seed = 5891 + zone * 57
	_environment()
	_road()
	_scenery()


func _process(dt: float) -> void:
	for rotor in _rotors:
		rotor.rotate_object_local(Vector3.FORWARD, dt * 0.67)


func _environment() -> void:
	var env := Environment.new()
	var sky := Sky.new()
	var mat := ShaderMaterial.new()
	mat.shader = SKY
	var sun := Vector3(-0.29, 0.164, -1.0)
	var horizon: Color = [Color("ffe5bc"), Color("ffbc78"), Color("ef719e")][zone]
	mat.set_shader_parameter("horizon", horizon)
	mat.set_shader_parameter("haze", [Color("82d6f0"), Color("f37a6e"), Color("4f3985")][zone])
	mat.set_shader_parameter("zenith", [Color("267ecc"), Color("6c5cba"), Color("0b1036")][zone])
	mat.set_shader_parameter("sun", [Color("fffad4"), Color("fff2a4"), Color("a9f9ff")][zone])
	mat.set_shader_parameter("direction", sun)
	mat.set_shader_parameter("night", zone == 2)
	sky.sky_material = mat
	env.sky = sky
	env.background_mode = Environment.BG_SKY
	env.fog_enabled = true
	env.fog_light_color = [Color("afddf7"), Color("faaa78"), Color("8654a4")][zone]
	env.fog_density = [0.00245, 0.0033, 0.00385][zone]
	env.fog_sky_affect = 0.0
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)
	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(4400, 4400)
	if zone == 1:
		var dust := StandardMaterial3D.new()
		dust.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
		dust.albedo_color = Color("d7825a")
		plane.material = dust
	else:
		var sea := ShaderMaterial.new()
		sea.shader = WATER
		sea.set_shader_parameter("shallow", Color("39e0ce") if zone == 0 else Color("493685"))
		sea.set_shader_parameter("deep", Color("087da5") if zone == 0 else Color("0e1749"))
		sea.set_shader_parameter("glint", Color("ffffda") if zone == 0 else Color("60f7ff"))
		sea.set_shader_parameter("direction", sun)
		plane.material = sea
	ground.mesh = plane
	ground.position.y = -4.0
	add_child(ground)


func _strip(g: Geo, a: Transform3D, b: Transform3D, x1: float, y1: float, x2: float, y2: float, col: Color) -> void:
	g.quad(a * Vector3(x1, y1, 0), a * Vector3(x2, y2, 0),
		b * Vector3(x2, y2, 0), b * Vector3(x1, y1, 0), col)


func _road() -> void:
	var steps := ceili(track.length / 3.2)
	var g := Geo.new()
	var road: Color = DECK[zone]
	var rail: Color = RAIL[zone]
	var accent: Color = ACCENT[zone]
	for i in steps:
		var d := i * track.length / steps
		var a := track.frame(d)
		var b := track.frame((i + 1) * track.length / steps)
		for side: float in [-1.0, 1.0]:
			for j in range(1, TREAD.size()):
				var inner := Vector3(TREAD[j - 1] * side, 0, 0)
				var outer := Vector3(TREAD[j] * side, 0, 0)
				g.fade(a * inner, b * inner, b * outer, a * outer,
					road.darkened(WEAR[j - 1]), road.darkened(WEAR[j]))
			var inside := 8.77 * side
			_strip(g, a, b, inside, 0, 9.0 * side, 0, WHITE)
			_strip(g, a, b, 9.0 * side, 0, 9.7 * side, 0.06, accent if i % 2 else WHITE)
			_strip(g, a, b, 9.7 * side, 0.06, 11.1 * side, 0.0, rail)
			_strip(g, a, b, 11.1 * side, 0, 11.1 * side, -1.0, rail.darkened(0.34))
			_strip(g, a, b, 11.08 * side, -0.88, 11.08 * side, 0.43, INK)
			_strip(g, a, b, 10.97 * side, 0.4, 11.22 * side, 0.4, WHITE)
			_strip(g, a, b, 10.97 * side, 0.38, 10.97 * side, 0.67, rail.lightened(0.25))
			_strip(g, a, b, 10.97 * side, 0.67, 11.22 * side, 0.67, WHITE)
			_strip(g, a, b, 10.98 * side, 0.98, 10.98 * side, 1.16, rail)
			_strip(g, a, b, 10.98 * side, 1.16, 11.19 * side, 1.16, WHITE if zone != 2 else CYAN)
			if i % 2 == 0:
				g.box(a * Vector3(11.14 * side, 0.64, 0), Vector3(0.19, 1.27, 0.19), INK, a.basis)
			if i % 4 == 0:
				_strip(g, a, b, 2.92 * side, 0.015, 3.07 * side, 0.015, Color("ced4da"))
				_strip(g, a, b, 10.925 * side, 0.46, 10.925 * side, 0.62, VOLT if zone != 2 else CYAN)
			if i % 7 == 0:
				g.box(a * Vector3(8.8 * side, -14.8, 0), Vector3(1.4, 28.6, 1.7), rail.darkened(0.31), a.basis)
			_strip(g, a, b, side * 7.98, 0.009, side * 8.055, 0.009, road.lightened(0.28))
			_strip(g, a, b, side * 8.2, 0.009, side * 8.235, 0.009, road.lightened(0.28))
			if i % 2 == 0 and zone == 2:
				_strip(g, a, b, 10.96 * side, 0.99, 10.96 * side, 1.15, NIGHT)
		if i % 38 == 37 or i == steps - 1:
			g.place(self)
			g = Geo.new()
	var shade := Geo.new()
	for i in Circuit.GATES:
		_gate(g, i)
		_pad(g, i)
		var d := track.length * i / Circuit.GATES
		_strip(shade, track.frame(d + 2.2), track.frame(d + 4.3), -11.0, 0.089, 11.0, 0.089, Color(INK, 0.29))
	if zone == 0:
		for d: float in [89.0, 254.0]:
			_strip(shade, track.frame(d), track.frame(d + 4.8), -11.0, 0.089, 11.0, 0.089, Color(INK, 0.33))
	shade.place(self, true)
	for i in Race.MAX_DRIVERS:
		var f := track.frame(-5.0 - 5.5 * i)
		var x := -2.6 if i % 2 == 0 else 2.6
		g.box(f * Vector3(x, 0.023, -2.76), Vector3(3.51, 0.018, 0.183), WHITE, f.basis)
		for sign_x in [-1.0, 1.0]:
			g.box(f * Vector3(x + 1.7 * sign_x, 0.022, -2.32), Vector3(0.111, 0.019, 0.854), WHITE, f.basis)
	g.place(self)


func _label(f: Transform3D, pos: Vector3, text: String, size: float, color: Color) -> void:
	var label := Label3D.new()
	label.text = text
	label.pixel_size = size / 64.0
	label.font_size = 64
	label.outline_size = 0
	label.modulate = color
	label.shaded = false
	label.transform = f.translated_local(pos)
	label.visibility_range_end = 230.0
	add_child(label)


func _gate(g: Geo, index: int) -> void:
	var f := track.frame(track.length * index / Circuit.GATES)
	var hot: Color = VOLT if index == 0 else CYAN
	for side: float in [-1.0, 1.0]:
		var p := Vector3(11.7 * side, 0, 0)
		g.box(f * (p + Vector3.UP * 3.914), Vector3(1.113, 8.5, 1.15), INK, f.basis)
		g.box(f * (p + Vector3(0, 4.1, 0.589)), Vector3(0.362, 7.81, 0.06), hot, f.basis)
		g.rod(f * (p + Vector3.UP * 4.4), f * Vector3(8.6 * side, 7.32, 0), 0.375, INK, 5)
		for j in 4:
			g.box(f * Vector3((8.0 + j * 0.876) * side, 7.86, 0.673), Vector3(0.408, 1.28, 0.056),
				hot, f.basis * Basis(Vector3.BACK, 0.39 * side))
	g.box(f * Vector3(0, 7.83, 0), Vector3(24.6, 1.813, 1.231), INK, f.basis)
	g.box(f * Vector3(0, 6.919, 0), Vector3(24.6, 0.139, 1.32), hot, f.basis)
	if index == 0:
		_label(f, Vector3(0, 7.91, 0.643), "D R I F T G L A S S   /   G P", 1.055, WHITE)
		for i in 32:
			for line in 2:
				g.box(f * Vector3((i - 15.5) * 0.55, 0.023, (line - 0.5) * 0.55),
					Vector3(0.55, 0.019, 0.55), WHITE if (i + line) % 2 == 0 else INK, f.basis)
	else:
		_label(f, Vector3(0, 7.91, 0.643), "G A T E     /     0%d" % index, 1.16, WHITE)


func _pad(g: Geo, index: int) -> void:
	var lane := track.pad_lane(index)
	var d := track.pad_distance(index)
	for i in 4:
		var f := track.frame(d + 3.0 * (i - 1.5))
		var x := lane
		g.box(f * Vector3(x, 0.061, 0), Vector3(4.7, 0.061, 3.04), Color("146481"), f.basis)
		for s: float in [-1.0, 1.0]:
			g.box(f * Vector3(x + 2.2 * s, 0.109, 0), Vector3(0.128, 0.024, 3.04), CYAN, f.basis)
			g.quad(f * Vector3(x, 0.125, -1.259), f * Vector3(x + s * 1.909, 0.125, 0.056),
				f * Vector3(x + s * 1.909, 0.125, 1.12), f * Vector3(x, 0.125, -0.22), CYAN)


func _scenery() -> void:
	var g := Geo.new()
	for i in ceili(track.length / 10.5):
		var d := 10.5 * i
		var f := track.frame(d)
		var bend := track.bend(d)
		var bridge := zone == 0 and d > 42.0 and d < 313.0
		var tunnel := (zone == 2 and d > 275 and d < 456) or (zone == 1 and d > 942 and d < 1062)
		if tunnel:
			_tunnel(g, f, i)
		elif not bridge:
			for side: float in [-1.0, 1.0]:
				var p := f * Vector3(side * _rng.randf_range(16, 23), -1.5, 0)
				if zone == 0 and _rng.randf() < 0.64:
					_island(g, p, _rng.randf_range(5.0, 8.0))
					_palm(g, p, _rng.randf_range(6, 13))
				elif zone == 1:
					_rock(g, p - Vector3.UP * 3.6, _rng.randf_range(6, 10), 0, Color("d38356"))
					if _rng.randf() < 0.49:
						_cactus(g, p - Vector3.UP * 1.8, _rng.randf_range(4.3, 10.0))
				elif zone == 2 and i % 2 == 0:
					var col := NIGHT if side > 0.0 else CYAN
					g.box(p, Vector3(6, 10, 7), INK)
					g.box(p + Vector3.UP * 4.82, Vector3(6.2, 0.22, 7.2), col)
				if i % 6 == 0:
					_flag(g, f, side, i)
				elif i % 4 == 2 and zone != 1:
					_lamp(g, f, side)
		if absf(bend) > 0.0063 and i % 2 == 0:
			_chevrons(g, f, signf(bend))
		if i % 14 == 13:
			g.place(self)
			g = Geo.new()
	if zone == 0:
		_bridge(g)
		_wheel(g, Vector3(98, -3, -166))
	for i in 125:
		var dist := _rng.randf_range(0, track.length)
		var f := track.frame(dist)
		var side := -1.0 if i % 2 == 0 else 1.0
		var p := f * Vector3(side * _rng.randf_range(34.0, 208.0), 0, 0)
		var r := _rng.randf_range(16.0, 51.0)
		if zone == 2:
			r *= 0.57
		if not _clear(p, r + 18.0):
			continue
		p.y = -4.2
		match zone:
			0:
				if i % 4 == 0:
					_boat(g, p, _rng.randf_range(10, 21))
				elif i % 5 == 1:
					_tower(g, p, r * 0.59, _rng.randf_range(31, 105))
				else:
					p.y = _rng.randf_range(0, 20)
					_island(g, p, r)
					if i % 3 == 0:
						_palm(g, p, 16.0)
			1:
				var h := _rng.randf_range(24, 110)
				_mesa(g, p, r, h)
				if i % 4 == 0:
					_turbine(g, p + Vector3.UP * h)
			2:
				_tower(g, p, r, _rng.randf_range(40, 182))
		if i % 12 == 0:
			g.place(self)
			g = Geo.new()
	for i in 64:
		var a := TAU * i / 64.0
		var radius := _rng.randf_range(536.0, 714.0)
		var center := Vector3(cos(a) * radius + 204.0, -6, sin(a) * radius - 55.0)
		if zone == 2:
			_tower(g, center, 34, _rng.randf_range(68, 218))
		else:
			_rock(g, center, _rng.randf_range(71, 163), _rng.randf_range(36, 128),
				Color("47678d") if zone == 0 else Color("85435a"))
	g.place(self)


func _clear(p: Vector3, radius: float) -> bool:
	for i in range(0, track.centers.size(), 6):
		var delta := track.centers[i] - p
		if delta.x * delta.x + delta.z * delta.z < radius * radius:
			return false
	return true


func _flag(g: Geo, f: Transform3D, side: float, i: int) -> void:
	var x := side * 12.6
	var hot: Color = VOLT if i % 12 == 0 else ACCENT[zone]
	g.rod(f * Vector3(x, -0.6, 0), f * Vector3(x, 8.56, 0), 0.093, INK)
	var far := x + side * 1.565
	g.quad(f * Vector3(x, 8.481, 0), f * Vector3(far, 8.162, -0.3),
		f * Vector3(far, 3.68, -0.3), f * Vector3(x, 2.52, 0), hot)
	for j in 3:
		var y := 5.25 + j * 0.72
		g.quad(f * Vector3(x, y, 0.07), f * Vector3(far, y + 0.68, -0.22),
			f * Vector3(far, y + 1.05, -0.22), f * Vector3(x, y + 0.37, 0.07), INK)


func _lamp(g: Geo, f: Transform3D, side: float) -> void:
	g.rod(f * Vector3(11.72 * side, -0.5, 0), f * Vector3(11.72 * side, 6.91, 0), 0.132, INK)
	g.rod(f * Vector3(11.72 * side, 6.9, 0), f * Vector3(9.85 * side, 8.25, 0), 0.151, INK)
	g.box(f * Vector3(8.96 * side, 8.16, 0), Vector3(2.41, 0.18, 0.55), INK, f.basis)
	g.box(f * Vector3(8.96 * side, 8.038, 0), Vector3(2.305, 0.103, 0.52),
		CYAN if zone == 2 else WHITE, f.basis)


func _chevrons(g: Geo, f: Transform3D, turn: float) -> void:
	var x := -12.68 * turn
	var col: Color = VOLT if zone != 2 else CYAN
	g.box(f * Vector3(x, 2.51, 0), Vector3(3.43, 2.18, 0.32), INK, f.basis)
	g.box(f * Vector3(x, 0.86, 0), Vector3(0.223, 1.82, 0.19), INK, f.basis)
	for i in 3:
		var p := x + (i - 1.0) * 0.962 - 0.296 * turn
		for s: float in [-1.0, 1.0]:
			g.quad(f * Vector3(p, 2.51 + s * 0.827, 0.179), f * Vector3(p + 0.441 * turn, 2.51 + s * 0.827, 0.179),
				f * Vector3(p + turn, 2.51, 0.179), f * Vector3(p + 0.556 * turn, 2.51, 0.179), col)


func _rock(g: Geo, p: Vector3, radius: float, h: float, color: Color) -> void:
	var tip := p + Vector3(0, h, 0)
	for i in 8:
		var a := Vector3(cos(TAU * i / 8.0), 0, sin(TAU * i / 8.0))
		var b := Vector3(cos(TAU * (i + 1) / 8.0), 0, sin(TAU * (i + 1) / 8.0))
		var low := Vector3.DOWN * (p.y + 6.0)
		g.tri(tip, p + a * radius, p + b * radius, color.darkened(0.1 + 0.09 * a.x))
		g.quad(p + a * radius, p + b * radius, p + b * radius * 1.05 + low,
			p + a * radius * 1.05 + low, color.darkened(0.28 + 0.15 * a.x))


func _island(g: Geo, p: Vector3, radius: float) -> void:
	_rock(g, p - Vector3.UP * 0.74, radius, 0.54, Color("edb47f"))
	_rock(g, p, radius * 0.82, radius * 0.11, Color("47956c"))


func _palm(g: Geo, p: Vector3, h: float) -> void:
	var top := p + Vector3(_rng.randf_range(-1.8, 1.8), h, 0)
	var mid := p.lerp(top, 0.563) + Vector3(0, 0, h * 0.062)
	g.rod(p, mid, 0.33, Color("874751"), 6, 0.227)
	g.rod(mid, top, 0.238, Color("ab6254"), 6, 0.154)
	for i in 10:
		var axis := Vector3(cos(2.4 * i), 0, sin(2.4 * i))
		var side := axis.cross(Vector3.UP) * h * 0.069
		var high := top + axis * h * 0.232 + Vector3.UP * h * _rng.randf_range(0.01, 0.18)
		var tip := high + axis * h * 0.22 - Vector3.UP * h * _rng.randf_range(0.07, 0.24)
		var leaf: Color = [Color("097969"), Color("28996c"), Color("62b55e")][i % 3]
		g.tri(top, high + side, high - side, leaf)
		g.tri(high + side, high - side, tip, leaf.darkened(0.17))


func _bridge(g: Geo) -> void:
	var stone := Color("e95149")
	for d: float in [83.0, 248.0]:
		var f := track.frame(d)
		for s: float in [-1.0, 1.0]:
			g.box(f * Vector3(13.1 * s, 11, 0), Vector3(2.413, 49.7, 3.635), stone, f.basis)
			g.box(f * Vector3(13.1 * s, 35.4, 0), Vector3(2.611, 1.515, 3.733), WHITE, f.basis)
			g.box(f * Vector3(13.1 * s, 36.462, 0), Vector3(1.21, 0.716, 1.2), VOLT, f.basis)
			g.rod(f * Vector3(12.6 * s, 9, 0), f * Vector3(6.1 * s, 15.08, 0), 0.701, stone)
		for h: float in [15.2, 30.5]:
			g.box(f * Vector3(0, h, 0), Vector3(26.8, 1.96, 3.1), stone, f.basis)
			g.box(f * Vector3(0, h - 1.01, 0), Vector3(25.1, 0.19, 3.13), WHITE, f.basis)
		g.rod(f * Vector3(12, 15, 0), f * Vector3(-12, 30, 0), 0.665, stone)
		g.rod(f * Vector3(-12, 15, 0), f * Vector3(12, 30, 0), 0.665, stone)
	for s: float in [-1.0, 1.0]:
		var prev := Vector3.ZERO
		for i in range(-8, 30):
			var d := 83.0 + i * (165.0 / 21)
			var f := track.frame(d)
			var h := 5.0 + 29.5 * pow(2.0 * fposmod(i / 21.0, 1.0) - 1.0, 2.0)
			var p := f * Vector3(s * 12.51, h, 0)
			if i != -8:
				g.rod(prev, p, 0.345, stone)
			g.rod(p, f * Vector3(s * 11.7, 0, 0), 0.078, stone)
			prev = p


func _boat(g: Geo, p: Vector3, h: float) -> void:
	g.box(p, Vector3(h * 0.72, 1.9, 3.3), WHITE)
	g.rod(p, p + Vector3.UP * h, 0.136, INK)
	g.tri(p + Vector3.UP * 1.72, p + Vector3.UP * h, p + Vector3(h * 0.38, 1.9, 1.7), WHITE)
	g.tri(p + Vector3.UP * 1.72, p + Vector3.UP * h * 0.79, p + Vector3(-h * 0.31, 1.9, -0.46), CORAL)


func _wheel(g: Geo, p: Vector3) -> void:
	var center := p + Vector3.UP * 38.0
	var last := center + Vector3.RIGHT * 32.0
	for i in 32:
		var angle := TAU * (i + 1) / 32.0
		var next := center + Vector3(cos(angle) * 32, sin(angle) * 32, 0)
		g.rod(last, next, 0.926, CORAL)
		g.rod(center, next, 0.186, WHITE, 4)
		if i % 2 == 0:
			g.box(next + Vector3.DOWN, Vector3(3.6, 2.66, 2.68), INK)
			g.box(next + Vector3.DOWN * 1.69, Vector3(3.743, 1.39, 2.792), CORAL if i % 4 else VOLT)
		last = next
	for s: float in [-1.0, 1.0]:
		g.rod(p + Vector3(s * 14.0, 0, 3.0), center, 1.432, WHITE)
	g.rod(center - Vector3.BACK * 3, center + Vector3.BACK * 3, 3.543, CORAL, 12)


func _mesa(g: Geo, p: Vector3, r: float, h: float) -> void:
	var colors := ["994762", "c46156", "a74a50", "df7956", "ffae64"]
	var heights := [0.0, 0.26, 0.36, 0.77, 0.93, 1.0]
	var radii := [1.0, 0.718, 0.692, 0.614, 0.582, 0.611]
	for i in 5:
		g.rod(p + Vector3.UP * h * heights[i], p + Vector3.UP * h * heights[i + 1],
			r * radii[i], Color(colors[i]), 7, r * radii[i + 1])


func _cactus(g: Geo, p: Vector3, h: float) -> void:
	var col := Color("33766c")
	g.rod(p, p + Vector3.UP * h, 0.489, col)
	for side: float in [-1.0, 1.0]:
		var arm := p + Vector3.UP * h * _rng.randf_range(0.39, 0.61)
		var end := arm + Vector3.RIGHT * 1.3 * side
		g.rod(arm, end, 0.289, col)
		g.rod(end - Vector3.UP * 0.288, end + Vector3.UP * (h * 0.232), 0.291, col)


func _turbine(g: Geo, p: Vector3) -> void:
	var hub := p + Vector3.UP * 46.0
	g.rod(p, hub, 1.91, WHITE, 8, 1.118)
	var blades := Geo.new()
	blades.rod(Vector3.ZERO, Vector3.BACK * 3.0, 2.6, WHITE)
	for i in 3:
		var axis := Basis(Vector3.BACK, TAU * i / 3.0)
		blades.tri(axis * Vector3(0, 0, 1.921), axis * Vector3(0, 26, 1.921),
			axis * Vector3(3.061, 6, 1.921), WHITE)
	var rotor := blades.place(self)
	rotor.position = hub
	_rotors.append(rotor)


func _tower(g: Geo, p: Vector3, r: float, h: float) -> void:
	var size := Vector3(1.511 * r, h, 1.207 * r)
	var color := Color("35597c") if zone == 0 else Color("25224e")
	var glow: Color = [Color("47e5f2"), Color("b2b0ff"), Color("ff558f")][_rng.randi_range(0, 2)]
	var top := p + Vector3.UP * h
	g.box(p + Vector3.UP * h * 0.5, size, color.lightened(_rng.randf_range(0, 0.126)))
	g.box(top, Vector3(size.x + 0.438, 0.902, size.z + 0.438), WHITE if zone == 0 else glow)
	g.box(top + Vector3.UP, Vector3(size.x * 0.68, 6.035, size.z * 0.73), color)
	for i in range(1, int(h / 4.12)):
		var strip := Vector3(size.x + 0.247, 1.384, size.z + 0.241)
		var tint := WHITE if zone == 0 else glow.darkened(_rng.randf_range(0.13, 0.66))
		if i % 7 != 0:
			g.box(top - Vector3.UP * i * 4.12, strip, tint)
	if h > 100:
		g.rod(top, top + Vector3.UP * 19.0, 0.719, glow)
		g.box(top + Vector3.UP * 19, Vector3(1.768, 1.768, 1.768), WHITE)


func _tunnel(g: Geo, f: Transform3D, i: int) -> void:
	var base := Color("2c2345") if zone == 2 else Color("6c3e52")
	var light := (NIGHT if i % 2 else CYAN) if zone == 2 else Color("ffb852")
	g.box(f * Vector3(0, 10.2, 0), Vector3(30.0, 1.303, 14.7), base, f.basis)
	g.box(f * Vector3(0, 9.48, 0), Vector3(26.0, 0.26, 0.664), light, f.basis)
	for s: float in [-1.0, 1.0]:
		g.box(f * Vector3(s * 14.138, 4.2, 0), Vector3(2.0, 11.56, 14.862), base, f.basis)
		g.box(f * Vector3(s * 12.993, 4.5, 0), Vector3(0.38, 10.346, 0.854), light, f.basis)
		g.rod(f * Vector3(s * 12.87, 6.5, 0), f * Vector3(s * 9.57, 9.6, 0), 0.37, light)
