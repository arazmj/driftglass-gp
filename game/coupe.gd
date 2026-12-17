class_name Coupe
extends Node3D

const INK := Color("101429")
const RUBBER := Color("101020")
const METAL := Color("7482a2")
const CHROME := Color("e6f7ff")
const GLASS := Color("172046")
const LAMP := Color("ff2856")
const TIRES := [Vector3(-1.0, 0.38, -1.43), Vector3(1.0, 0.38, -1.43),
	Vector3(-1.0, 0.38, 1.39), Vector3(1.0, 0.38, 1.39)]

var model: int
var paint: Color
var _wheels: Array[MeshInstance3D] = []
var _exhaust: MeshInstance3D
var _brakes: MeshInstance3D
var _body := Node3D.new()
var _roll := 0.0
var _pitch := 0.0
var _spin := 0.0


func _init(style: int, finish: int, ghost := false) -> void:
	model = style
	paint = Race.PAINT[finish]
	add_child(_body)
	var g := Geo.new()
	_shell(g)
	_glazing(g)
	_tail(g)
	_nose(g)
	_details(g)
	var shell := g.place(_body)
	var wheel := _wheel()
	for p in TIRES:
		var w := MeshInstance3D.new()
		w.mesh = wheel
		add_child(w)
		w.position = p
		_wheels.append(w)
	if ghost:
		var film := StandardMaterial3D.new()
		film.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
		film.albedo_color = Color(0.25, 1.0, 0.92, 0.29)
		film.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
		shell.material_override = film
		for w in _wheels:
			w.material_override = film
		return
	var fx := Geo.new()
	var lights := Geo.new()
	for s in [-1.0, 1.0]:
		var p := Vector3(s * 0.73, 0.31, 2.33)
		fx.rod(p, p + Vector3.BACK * 1.4, 0.144, Color("1da9ff"), 7, 0.002)
		fx.rod(p, p + Vector3.BACK * 0.91, 0.156, Color("5cfff5"), 7, 0.012)
		fx.rod(p, p + Vector3.BACK * 0.47, 0.17, CHROME, 7, 0.024)
		lights.box(Vector3(0.59 * s, 0.772, 2.328), Vector3(0.74, 0.096, 0.025), Color("ff7772"))
	lights.box(Vector3(0, 0.916, 2.28), Vector3(0.54, 0.04, 0.02), Color("ff344a"))
	_exhaust = fx.place(_body)
	_brakes = lights.place(_body)
	_exhaust.hide()
	_brakes.hide()
	_shadow()


func animate(car: Race.Car, dt: float) -> void:
	var speed := car.speed
	_roll = lerpf(_roll, car.steer * speed * 0.00085, 1.0 - exp(-9.0 * dt))
	_pitch = lerpf(_pitch, -0.032 if car.braking else 0.021 if car.boosting else 0.0, 1.0 - exp(-8.0 * dt))
	_body.rotation = Vector3(_pitch, 0, _roll)
	_brakes.visible = car.braking
	_exhaust.visible = car.boosting and speed > 2.0
	_spin = fmod(_spin - speed * dt / 0.38, TAU)
	for w in _wheels:
		w.rotation = Vector3(_spin, -car.steer * 0.2 if w.position.z < 0.0 else PI, 0)


func _shell(g: Geo) -> void:
	# z, half width, shoulder height, deck height. Join matching body panels.
	var stations := [
		Vector4(-2.36, 0.91, 0.50, 0.62), Vector4(-2.13, 1.04, 0.62, 0.72),
		Vector4(-1.47, 1.094, 0.77, 0.85), Vector4(-0.94, 1.055, 0.76, 0.88),
		Vector4(0.15, 1.013, 0.72, 0.86), Vector4(0.96, 1.07, 0.78, 0.91),
		Vector4(1.44, 1.114, 0.80, 0.95), Vector4(2.05, 1.10, 0.81, 0.96),
		Vector4(2.26, 1.034, 0.77, 0.90)
	]
	var shades := [INK, paint.darkened(0.42), paint.darkened(0.14), paint, paint.lightened(0.26),
		paint, paint.lightened(0.11), INK, paint, INK]
	for s in [-1.0, 1.0]:
		var last: Array = []
		for p in stations:
			var x: float = p.y * s
			var row := [
				Vector3(0, 0.18, p.x), Vector3(x * 0.948, 0.18, p.x),
				Vector3(x * 0.971, 0.32, p.x), Vector3(x, p.z - 0.092, p.x),
				Vector3(x, p.z, p.x), Vector3(x * 0.945, p.w, p.x),
				Vector3(x * 0.79, p.w - 0.017, p.x), Vector3(s * 0.224, p.w - 0.014, p.x),
				Vector3(s * 0.175, p.w - 0.014, p.x), Vector3(s * 0.14, p.w - 0.014, p.x),
				Vector3(0.0, p.w - 0.014, p.x)
			]
			if not last.is_empty():
				for j in row.size() - 1:
					g.quad(last[j], last[j + 1], row[j + 1], row[j], shades[j])
			last = row
		g.box(Vector3(s * 1.024, 0.2, 0), Vector3(0.146, 0.1, 2.29), INK)
		g.box(Vector3(s * 1.045, 0.259, 0), Vector3(0.107, 0.038, 1.88), paint.lightened(0.2))
		g.quad(Vector3(s * 1.04, 0.32, -0.82), Vector3(s * 1.084, 0.665, 0.89),
			Vector3(s * 1.09, 0.68, 1.0), Vector3(s * 1.047, 0.32, 0.72), INK)
		for j in 3:
			var z := -0.63 + j * 0.195
			g.quad(Vector3(s * 1.066, 0.46, z), Vector3(s * 1.064, 0.46, z + 0.1),
				Vector3(s * 1.063, 0.698, z + 0.26), Vector3(s * 1.065, 0.698, z + 0.16), CHROME)
		g.box(Vector3(s * 1.059, 0.734, 0.454), Vector3(0.024, 0.035, 0.206), INK)
		g.rod(Vector3(0.94 * s, 0.86, -0.628), Vector3(1.146 * s, 0.947, -0.69), 0.048, INK)
		g.box(Vector3(1.161 * s, 0.982, -0.72), Vector3(0.21, 0.106, 0.16), paint)
		g.box(Vector3(1.16 * s, 0.98, -0.632), Vector3(0.175, 0.076, 0.014), METAL)
		for z in [-1.43, 1.39]:
			for i in 12:
				var a := PI * i / 12.0
				var b := PI * (i + 1) / 12.0
				var origin := Vector3(s * 1.11, 0.38, z)
				var v := Vector3(0, sin(a), cos(a))
				var w := Vector3(0, sin(b), cos(b))
				g.tri(origin, origin + v * 0.42, origin + w * 0.42, INK)
				g.quad(origin + v * 0.421, origin + w * 0.421, origin + w * 0.451, origin + v * 0.451, paint)
				g.quad(origin + v * 0.451, origin + w * 0.451, origin + w * 0.451 - Vector3.RIGHT * s * 0.108,
					origin + v * 0.451 - Vector3.RIGHT * s * 0.108, paint.lightened(0.13))


func _glazing(g: Geo) -> void:
	var roof: float = [1.414, 1.322, 1.505][model]
	var rear: float = [0.735, 0.594, 1.07][model]
	var rear_base: float = [1.67, 1.75, 1.52][model]
	var front := -0.342
	var sky := Color("5084ab")
	for s in [-1.0, 1.0]:
		var a := Vector3(0.936 * s, 0.848, -1.116)
		var b := Vector3(0.736 * s, roof - 0.05, front)
		var c := Vector3(0.725 * s, roof - 0.047, rear)
		var d := Vector3(0.94 * s, 0.912, rear_base)
		var bb := Vector3(0.644 * s, roof, front)
		var cc := Vector3(0.653 * s, roof - 0.008, rear)
		g.quad(a, b, c, d, INK)
		g.quad(b, bb, cc, c, paint.lightened(0.16))
		g.quad(a, b, bb, Vector3(0.835 * s, 0.862, -1.116), paint)
		g.quad(c, cc, Vector3(0.766 * s, 0.91, rear_base), d, paint)
		var out := Vector3(0.02 * s, 0, 0)
		var left := a.lerp(d, 0.068) + out
		var right := a.lerp(d, 0.84) + out
		g.fade(left, right, c.lerp(b, 0.08) + out, b.lerp(c, 0.033) + out, GLASS, Color("3d638d"))
		g.tri(left, b.lerp(c, 0.033) + out * 1.3, b.lerp(c, 0.47) + out * 1.3, Color("385e88"))
		g.quad(a.lerp(d, 0.603) + out * 1.4, a.lerp(d, 0.632) + out * 1.4,
			b.lerp(c, 0.85) + out * 1.4, b.lerp(c, 0.795) + out * 1.4, INK)
		g.quad(cc, c, d, right + out * 1.8, paint.darkened(0.05))
		g.quad(bb, cc, Vector3(0.0, roof - 0.008, rear), Vector3(0.0, roof, front), paint.lightened(0.06))
		g.quad(Vector3(0.142 * s, roof + 0.004, front), Vector3(0.142 * s, roof - 0.004, rear),
			Vector3(0, roof - 0.004, rear), Vector3(0, roof + 0.004, front), INK)
		g.quad(Vector3(0.224 * s, roof + 0.005, front), Vector3(0.224 * s, roof - 0.003, rear),
			Vector3(0.177 * s, roof - 0.003, rear), Vector3(0.177 * s, roof + 0.005, front), INK)
	var f := Vector3(0.648, roof, front)
	var low := Vector3(0.841, 0.862, -1.118)
	g.fade(_flip(low), low, f, _flip(f), GLASS, sky)
	g.tri(_flip(low) + Vector3.UP * 0.005, _flip(f) + Vector3.UP * 0.005,
		f + Vector3.UP * 0.005, Color("4c749a"))
	var r := Vector3(0.66, roof - 0.008, rear)
	var back := Vector3(0.805, 0.94, rear_base)
	g.fade(_flip(back), back, r, _flip(r), Color("121a31"), Color("426684"))
	for i in 6:
		var a := r.lerp(back, (i + 1.0) / 7.0) + Vector3(0.0, 0.009, 0.012)
		g.rod(_flip(a), a, 0.016 if model == 1 else 0.006, INK, 4)


func _flip(p: Vector3) -> Vector3:
	return Vector3(-p.x, p.y, p.z)


func _tail(g: Geo) -> void:
	g.box(Vector3(0, 0.522, 2.18), Vector3(2.068, 0.62, 0.161), paint.darkened(0.22))
	g.box(Vector3(0, 0.736, 2.241), Vector3(2.015, 0.264, 0.107), INK)
	g.box(Vector3(0, 0.374, 2.239), Vector3(1.815, 0.308, 0.096), INK)
	g.box(Vector3(0, 0.25, 2.24), Vector3(2.148, 0.17, 0.19), RUBBER)
	g.box(Vector3(0, 0.489, 2.31), Vector3(0.489, 0.171, 0.041), CHROME)
	for i in 5:
		g.box(Vector3(-0.161 + 0.079 * i, 0.49, 2.333), Vector3(0.042, 0.094, 0.008),
			INK, Basis(Vector3.BACK, -0.22))
		g.box(Vector3(-0.4 + i * 0.2, 0.242, 2.29), Vector3(0.047, 0.202, 0.32), Color("242b3c"))
	for s in [-1.0, 1.0]:
		var p := Vector3(s * 0.73, 0.31, 2.31)
		g.rod(p - Vector3.BACK * 0.152, p + Vector3.BACK * 0.052, 0.139, METAL, 12)
		g.rod(p, p + Vector3.BACK * 0.055, 0.103, INK, 12)
		if model == 2:
			for x in [0.487, 0.83]:
				var lamp := Vector3(s * x, 0.738, 2.302)
				g.rod(lamp, lamp + Vector3.BACK * 0.008, 0.12, LAMP, 16)
				g.rod(lamp, lamp + Vector3.BACK * 0.011, 0.073, Color("681936"), 16)
		else:
			g.box(Vector3(s * 0.59, 0.778, 2.305), Vector3(0.77, 0.069, 0.023), LAMP)
			g.box(Vector3(s * 0.61, 0.798, 2.32), Vector3(0.715, 0.018, 0.01), Color("ffa17e"))
			for i in 3:
				g.box(Vector3(s * (0.57 + 0.16 * i), 0.696, 2.307), Vector3(0.112, 0.051, 0.022),
					LAMP, Basis(Vector3.BACK, -0.25 * s))
		g.box(Vector3(s * 0.525, 0.556, 2.281), Vector3(0.343, 0.03, 0.06), paint.lightened(0.16))
		g.box(Vector3(s * 0.046, 0.745, 2.302), Vector3(0.043, 0.082, 0.019),
			CHROME, Basis(Vector3.BACK, -0.42))
		var h := 0.09 if model == 0 else 0.25
		g.box(Vector3(s * 0.643, 0.959 + h * 0.5, 2.059), Vector3(0.068, h, 0.18), INK)
		if model != 0:
			g.box(Vector3(s * 1.117, 1.205, 2.076), Vector3(0.039, 0.194, 0.392), paint)
	var y := 1.06 if model == 0 else 1.22
	g.box(Vector3(0, y, 2.061), Vector3(2.258, 0.077, 0.272), INK)
	g.box(Vector3(0, y + 0.038, 2.186), Vector3(2.262, 0.04, 0.04), paint)


func _nose(g: Geo) -> void:
	g.box(Vector3(0, 0.386, -2.286), Vector3(1.839, 0.421, 0.15), paint.darkened(0.18))
	g.box(Vector3(0, 0.297, -2.362), Vector3(1.036, 0.241, 0.033), INK)
	g.box(Vector3(0, 0.173, -2.301), Vector3(2.061, 0.081, 0.23), RUBBER)
	for s in [-1.0, 1.0]:
		g.box(Vector3(s * 0.733, 0.347, -2.366), Vector3(0.283, 0.204, 0.022), INK)
		g.box(Vector3(s * 0.687, 0.555, -2.364), Vector3(0.483, 0.122, 0.038), INK)
		g.box(Vector3(s * 0.694, 0.58, -2.389), Vector3(0.43, 0.054, 0.015), CHROME)
		g.box(Vector3(s * 0.869, 0.54, -2.39), Vector3(0.07, 0.091, 0.015), Color("7ffcff"))
		g.quad(Vector3(s * 0.475, 0.615, -2.371), Vector3(s * 0.942, 0.618, -2.342),
			Vector3(s * 0.917, 0.732, -2.091), Vector3(s * 0.691, 0.722, -2.12), GLASS)
		for i in 3:
			g.box(Vector3(0.47 * s, 0.803 + 0.024 * i, -1.71 + i * 0.13),
				Vector3(0.3, 0.027, 0.078), INK)


func _details(g: Geo) -> void:
	g.box(Vector3(0, 0.154, 0.0), Vector3(1.85, 0.156, 4.26), RUBBER)
	if model == 2:
		g.box(Vector3(0, 1.55, 0.07), Vector3(0.746, 0.11, 0.486), paint)
		g.box(Vector3(0, 1.55, -0.185), Vector3(0.66, 0.072, 0.028), INK)


func _wheel() -> ArrayMesh:
	var g := Geo.new()
	var x := Vector3.RIGHT
	g.rod(-x * 0.166, x * 0.166, 0.377, RUBBER, 20)
	for sign_x: float in [-1.0, 1.0]:
		var p := x * 0.166 * sign_x
		g.rod(p, p * 1.02, 0.281, METAL, 20)
		g.rod(p, p * 1.05, 0.246, Color("171c2e"), 20)
		for i in 7:
			var axis := Basis(Vector3.RIGHT, TAU * i / 7.0)
			g.box(p * 1.095 + axis.y * 0.14, Vector3(0.019, 0.248, 0.045), CHROME, axis)
		g.rod(p, p * 1.19, 0.077, paint, 8)
	return g.build()


func _shadow() -> void:
	var g := Geo.new()
	var dark := Color(0.035, 0.025, 0.09, 0.75)
	var clear := Color(0.035, 0.025, 0.09, 0.0)
	var outline := [Vector3(-1.16, 0.048, 1.95), Vector3(-1.16, 0.048, -1.95),
		Vector3(-0.906, 0.048, -2.35), Vector3(0.906, 0.048, -2.35), Vector3(1.16, 0.048, -1.95),
		Vector3(1.16, 0.048, 1.95), Vector3(0.97, 0.048, 2.28), Vector3(-0.97, 0.048, 2.28)]
	for i in outline.size():
		var a: Vector3 = outline[i - 1]
		var b: Vector3 = outline[i]
		g.tri(Vector3(0, 0.048, 0), a, b, dark)
		g.fade(a, b, b * Vector3(1.51, 1, 1.2), a * Vector3(1.51, 1, 1.2), dark, clear)
	g.place(self, true)
