class_name Circuit
extends RefCounted

const NAMES := ["Glasswater Key", "Saffron Ridge", "Ion Harbor"]
const REGIONS := ["SOUTHERN ISLES", "COPPER HIGHLANDS", "METRO DISTRICT"]
const HINTS := [
	"Open sweepers and a fast run across the bay.",
	"Climb through the mesas. Brake before the summit.",
	"Late apexes and neon tunnels along the waterfront."
]
const WIDTH := 9.0
const GATES := 6
const PAD_LANES := [-4.2, 4.2, 0.0, -4.2, 4.2, 0.0]

# Closed centerlines in metres. The grid sits on the straight through the origin.
const ROUTES := [
	[
		Vector3(0, 3, 0), Vector3(0, 5, -145), Vector3(8, 7, -290),
		Vector3(99, 10, -394), Vector3(250, 9, -410), Vector3(372, 3, -359),
		Vector3(396, 1, -249), Vector3(335, 2, -149), Vector3(356, 6, -54),
		Vector3(452, 13, 46), Vector3(450, 12, 151), Vector3(358, 7, 231),
		Vector3(225, 3, 221), Vector3(113, 1, 249), Vector3(22, 2, 194),
		Vector3(0, 2, 104)
	],
	[
		Vector3(0, 4, 0), Vector3(0, 11, -125), Vector3(-38, 19, -231),
		Vector3(-10, 22, -324), Vector3(115, 24, -363), Vector3(184, 29, -456),
		Vector3(299, 35, -493), Vector3(364, 37, -418), Vector3(312, 31, -317),
		Vector3(338, 24, -234), Vector3(490, 17, -181), Vector3(548, 10, -82),
		Vector3(480, 5, 13), Vector3(353, 1, 96), Vector3(324, 2, 200),
		Vector3(203, 5, 268), Vector3(95, 8, 189), Vector3(12, 5, 129)
	],
	[
		Vector3(0, 8, 0), Vector3(0, 8, -154), Vector3(54, 6, -246),
		Vector3(197, 3, -257), Vector3(255, 1, -347), Vector3(360, 2, -368),
		Vector3(427, 4, -304), Vector3(438, 8, -173), Vector3(399, 11, -83),
		Vector3(273, 15, -65), Vector3(205, 15, 10), Vector3(230, 12, 95),
		Vector3(374, 9, 140), Vector3(412, 6, 219), Vector3(340, 3, 301),
		Vector3(206, 4, 307), Vector3(150, 8, 233), Vector3(38, 9, 192),
		Vector3(0, 8, 112)
	]
]

var index: int
var length := 0.0
var bounds := Rect2()
var centers := PackedVector3Array()
var _directions := PackedVector3Array()
var _bends := PackedFloat32Array()
var _scale: float


func _init(route: int) -> void:
	index = route
	var points: Array = ROUTES[index]
	var path := PackedVector3Array([points[0]])
	var lengths := PackedFloat32Array([0.0])
	for i in points.size():
		var start: Vector3 = points[i]
		for j in range(1, 81):
			var p := start.cubic_interpolate(points[(i + 1) % points.size()], points[i - 1],
				points[(i + 2) % points.size()], j / 80.0)
			length += p.distance_to(path[-1])
			path.append(p)
			lengths.append(length)

	# Uniform arc length makes one distance coordinate serve physics, scenery and map.
	var count := ceili(length / 1.8)
	_scale = count / length
	var cursor := 1
	for i in count:
		var d := i / _scale
		while lengths[cursor] < d:
			cursor += 1
		var t := inverse_lerp(lengths[cursor - 1], lengths[cursor], d)
		var p := path[cursor - 1].lerp(path[cursor], t)
		centers.append(p)
		bounds = bounds.expand(Vector2(p.x, p.z))
	for i in count:
		_directions.append((centers[(i + 1) % count] - centers[i - 1]).normalized())
	for i in count:
		var change := _directions[(i + 4) % count] - _directions[i - 4]
		_bends.append(change.dot(_directions[i].cross(Vector3.UP)) * _scale / 8.0)


func center(d: float) -> Vector3:
	var s := fposmod(d, length) * _scale
	var i := int(s) % centers.size()
	return centers[i].lerp(centers[(i + 1) % centers.size()], s - floorf(s))


func bend(d: float) -> float:
	return _bends[int(fposmod(d, length) * _scale) % centers.size()]


func frame(d: float) -> Transform3D:
	var s := fposmod(d, length) * _scale
	var i := int(s) % centers.size()
	var j := (i + 1) % centers.size()
	var t := s - floorf(s)
	var forward := _directions[i].lerp(_directions[j], t).normalized()
	var right := forward.cross(Vector3.UP).normalized()
	return Transform3D(Basis(right, right.cross(forward), -forward), centers[i].lerp(centers[j], t))


func pad_distance(i: int) -> float:
	return length * (i + 0.48) / GATES


func pad_lane(i: int) -> float:
	return PAD_LANES[(i + index) % GATES]
