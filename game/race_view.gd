class_name RaceView
extends Node3D

const CAMERAS := ["Chase", "High", "Bonnet"]
var course: Circuit
var cameras: Array[Camera3D] = []
var vehicles: Array[Coupe] = []
var camera_mode := [0, 0]
var _environment: Scenery
var _camera_root := Node.new()
var _actors := Node3D.new()
var _ghost: Coupe
var _distance := PackedFloat32Array()
var _offset := PackedFloat32Array()
var _yaw := PackedFloat32Array()
var _show_time := 0.0
var _trails: Array[Array] = []
var _ribbons := MeshInstance3D.new()
var _stream := ImmediateMesh.new()


func _ready() -> void:
	add_child(_camera_root)
	add_child(_actors)
	add_child(_ribbons)
	_ribbons.mesh = _stream
	var mat := StandardMaterial3D.new()
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.cull_mode = BaseMaterial3D.CULL_DISABLED
	mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	mat.vertex_color_use_as_albedo = true
	_ribbons.material_override = mat


func _load_track(track: Circuit, count: int) -> void:
	if not course or course.index != track.index:
		course = track
		if _environment:
			_environment.free()
		_environment = Scenery.new(track)
		add_child(_environment)
	for child in _actors.get_children():
		child.free()
	_ghost = null
	vehicles.clear()
	_trails.clear()
	_stream.clear_surfaces()
	if cameras.size() == count:
		return
	cameras.clear()
	for child in _camera_root.get_children():
		child.free()
	for i in count:
		var cam := Camera3D.new()
		cam.near = 0.095
		cam.far = 1600
		cameras.append(cam)
		if count == 1:
			_camera_root.add_child(cam)
		else:
			var panel := SubViewportContainer.new()
			panel.mouse_filter = Control.MOUSE_FILTER_IGNORE
			panel.stretch = true
			panel.size = Vector2(720, 810)
			panel.position.x = 720.0 * i
			_camera_root.add_child(panel)
			var vp := SubViewport.new()
			vp.world_3d = get_viewport().world_3d
			vp.msaa_3d = Viewport.MSAA_4X
			vp.render_target_update_mode = SubViewport.UPDATE_ALWAYS
			panel.add_child(vp)
			vp.add_child(cam)
		cam.make_current()


func showroom(track: Circuit, model: int, paint: int) -> void:
	_load_track(track, 1)
	var car := Coupe.new(model, paint)
	_actors.add_child(car)
	vehicles.append(car)
	car.transform = track.frame(-24.0).translated_local(Vector3(0.35, 0.028, 0))
	cameras[0].fov = 34.5
	orbit(0.0, false, false)


func orbit(dt: float, garage: bool, still: bool) -> void:
	if not still:
		_show_time += dt
	var cam := cameras[0]
	var a := _show_time * 0.37 + 0.68 if garage else 0.69 + 0.223 * sin(_show_time * 0.25)
	var origin := vehicles[0].global_position
	cam.h_offset = -1.81
	cam.v_offset = 0.158
	cam.position = origin + Vector3(sin(a) * 7.64, 1.485 + sin(_show_time * 0.51) * 0.202, cos(a) * 7.64)
	cam.look_at(origin + Vector3.UP * 0.816)


func grid(race: Race, seats: Array[int], ghost: Ghost) -> void:
	_load_track(race.circuit, seats.size())
	_distance.clear()
	_offset.clear()
	_yaw.clear()
	for car in race.cars:
		var body := Coupe.new(car.model, car.color)
		_actors.add_child(body)
		vehicles.append(body)
		_distance.append(car.distance)
		_offset.append(car.offset)
		_yaw.append(car.visual_angle())
		_trails.append([])
	if ghost:
		_make_ghost(ghost.model)
	for cam in cameras:
		cam.h_offset = 0
		cam.v_offset = 0
		cam.fov = 56.0
	render(race, seats, ghost, 0.0, 0.0, false)


func _make_ghost(model: int) -> void:
	if _ghost:
		_ghost.free()
	_ghost = Coupe.new(model, 2, true)
	_actors.add_child(_ghost)


func _pose(d: float, x: float, yaw: float) -> Transform3D:
	return course.frame(d).translated_local(Vector3(x, 0.028, 0)).rotated_local(Vector3.UP, -yaw)


func render(race: Race, seats: Array[int], ghost: Ghost, dt: float, age: float, still: bool) -> void:
	_stream.clear_surfaces()
	var started := false
	for car in race.cars:
		var i := car.slot
		var body := vehicles[i]
		body.visible = not car.retired
		if car.retired:
			continue
		var extrapolate := minf(0.12, age) * car.speed
		var distance := car.distance + extrapolate * cos(car.angle)
		var x := car.offset + extrapolate * sin(car.angle)
		var smooth := 1.0 - exp(-20.0 * dt)
		if race.mode == "lan" and dt > 0.0:
			_distance[i] = lerpf(_distance[i] + car.speed * dt, distance, smooth)
			_offset[i] = lerpf(_offset[i], x, smooth)
		else:
			_distance[i] = distance
			_offset[i] = x
		_yaw[i] = lerpf(_yaw[i], car.visual_angle(), smooth)
		body.transform = _pose(_distance[i], _offset[i], _yaw[i])
		body.animate(car, dt)
		if not still:
			started = _trail(i, car, dt, started)
	if started:
		_stream.surface_end()
	if ghost and ghost.best > 0.0:
		var player := race.cars[0]
		if _ghost.model != ghost.model:
			_make_ghost(ghost.model)
		var time := race.clock - player.lap_start
		var pose := ghost.sample(time)
		_ghost.visible = time > 0.0 and time < ghost.best and absf(pose.x - fposmod(player.distance, course.length)) > 3.0
		_ghost.transform = _pose(pose.x, pose.y, pose.z)
	elif ghost:
		_ghost.hide()
	for i in seats.size():
		_follow(cameras[i], race.cars[seats[i]], camera_mode[i], dt, still)


func _follow(cam: Camera3D, car: Race.Car, mode: int, dt: float, still: bool) -> void:
	var i := car.slot
	var split := cameras.size() > 1
	var d := _distance[i]
	var x := _offset[i]
	var speed := clampf(car.speed / 74.0, 0, 1.18)
	var base_fov: float = [56.5, 54.0, 68.0][mode] + (9.0 if split else 0.0)
	var target_fov := base_fov + (0.0 if still else speed * 7.0 + (5.0 if car.boosting else 0.0))
	cam.fov = lerpf(cam.fov, target_fov, 1.0 if dt <= 0.0 else 1.0 - exp(-6.7 * dt))
	var pivot := course.frame(d).translated_local(Vector3(x, 0, 0))
	var yaw := _yaw[i] * (0.25 if mode != 2 else 0.55)
	var height: float = [3.13, 4.97, 1.543][mode]
	var rear: float = [6.928, 8.987, -0.76][mode]
	if split and mode != 2:
		rear += 1.072
		height += 0.646
	var arm := pivot.rotated_local(Vector3.UP, -yaw)
	cam.position = arm * Vector3(0.0, height, rear)
	var ahead := 7.2 if mode != 2 else 15.0
	var target := course.frame(d + ahead) * Vector3(x * 0.95, 0.59, 0.0)
	cam.look_at(target + pivot.basis.x * yaw * ahead, pivot.basis.y)
	if not still:
		cam.rotate_object_local(Vector3.BACK, -car.steer * speed * 0.024)
		if car.impact > 0.26:
			cam.position.y += sin(car.impact * 114.0) * (car.impact - 0.26) * 0.529


func _trail(i: int, car: Race.Car, dt: float, started: bool) -> bool:
	var history := _trails[i]
	for point in history:
		point.life -= dt
	while not history.is_empty() and history[0].life <= 0.0:
		history.pop_front()
	if (car.drift > 0.0 or car.boosting) and car.speed > 10.0 and dt > 0.0:
		var hot := car.boosting
		var p := vehicles[i].transform.translated_local(Vector3(0, 0.31 if hot else 0.065, 2.34 if hot else 1.5))
		history.append({"life": 0.29, "p": p.origin, "x": p.basis.x, "hot": hot})
	for j in range(1, history.size()):
		var a: Dictionary = history[j - 1]
		var b: Dictionary = history[j]
		if a.hot != b.hot or a.p.distance_squared_to(b.p) > 18.0:
			continue
		if not started:
			_stream.surface_begin(Mesh.PRIMITIVE_TRIANGLES)
			started = true
		var color := Color("4beaff") if b.hot else Color("090925")
		color.a = b.life * 1.48
		_stream.surface_set_color(color)
		for side: float in [-1.0, 1.0]:
			var x := (0.727 if b.hot else 1.0) * side
			_stream.surface_add_vertex(a.p + a.x * (x - 0.14))
			_stream.surface_add_vertex(a.p + a.x * (x + 0.14))
			_stream.surface_add_vertex(b.p + b.x * (x - 0.14))
			_stream.surface_add_vertex(b.p + b.x * (x - 0.14))
			_stream.surface_add_vertex(b.p + b.x * (x + 0.14))
			_stream.surface_add_vertex(a.p + a.x * (x + 0.14))
	return started
