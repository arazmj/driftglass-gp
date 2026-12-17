class_name Ghost
extends RefCounted

# One sample every third physics tick: road distance, lateral offset and yaw.
const STRIDE := 3
const RATE := 20
var best := 0.0
var model := 0
var new_record := false
var _reference := PackedFloat32Array()
var _recording := PackedFloat32Array()
var _lap := 0
var _frame := 0
var _path: String


func _init(course_index: int, persist := true) -> void:
	if not persist:
		return
	_path = "user://trial_%d.dgp" % course_index
	if not FileAccess.file_exists(_path):
		return
	var file := FileAccess.open(_path, FileAccess.READ)
	if not file or file.get_length() > 2000000 or file.get_length() % 4 != 0:
		push_warning("Cannot open time trial record: " + _path)
		return
	var data := file.get_buffer(file.get_length()).to_float32_array()
	if data.size() < 8 or (data.size() - 2) % STRIDE != 0 or data[0] <= 0.0 or data[1] < 0 or data[1] >= Race.CHASSIS.size():
		push_warning("Malformed time trial record: " + _path)
		return
	for value in data:
		if not is_finite(value):
			push_warning("Invalid time trial sample: " + _path)
			return
	best = data[0]
	model = int(data[1])
	_reference = data.slice(2)


func update(race: Race) -> Error:
	if race.clock <= 0.0:
		return OK
	var car := race.cars[0]
	var result := OK
	if car.laps_done() != _lap:
		if (best == 0.0 or car.last_lap < best) and not _recording.is_empty():
			_recording.append_array([race.circuit.length, car.offset, car.visual_angle()])
			best = car.last_lap
			model = car.model
			new_record = true
			_reference = _recording
			if not _path.is_empty():
				result = _save()
		_recording = PackedFloat32Array()
		_lap = car.laps_done()
		_frame = 0
	if _frame % 3 == 0 and _frame < 60 * 3600:
		_recording.append_array([car.distance - _lap * race.circuit.length, car.offset, car.visual_angle()])
	_frame += 1
	return result


func _save() -> Error:
	var file := FileAccess.open(_path, FileAccess.WRITE)
	if not file:
		return FileAccess.get_open_error()
	var data := PackedFloat32Array([best, model])
	data.append_array(_reference)
	if not file.store_buffer(data.to_byte_array()):
		return ERR_FILE_CANT_WRITE
	return OK


func sample(time: float) -> Vector3:
	var t := maxf(0.0, time * RATE)
	var i := mini(int(t) * STRIDE, _reference.size() - 2 * STRIDE)
	return Vector3(_reference[i], _reference[i + 1], _reference[i + 2]).lerp(
		Vector3(_reference[i + 3], _reference[i + 4], _reference[i + 5]), t - floorf(t))
