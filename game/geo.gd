class_name Geo
extends RefCounted

# Batch small, flat-shaded shapes into one mesh per car or section of scenery.
var _points := PackedVector3Array()
var _colors := PackedColorArray()


func tri(a: Vector3, b: Vector3, c: Vector3, color: Color) -> void:
	_points.append(a)
	_points.append(b)
	_points.append(c)
	_colors.append(color)
	_colors.append(color)
	_colors.append(color)


func quad(a: Vector3, b: Vector3, c: Vector3, d: Vector3, color: Color) -> void:
	tri(a, b, c, color)
	tri(a, c, d, color)


func fade(a: Vector3, b: Vector3, c: Vector3, d: Vector3, start: Color, end: Color) -> void:
	_points.append_array([a, b, c, a, c, d])
	_colors.append_array([start, start, end, start, end, end])


func box(p: Vector3, size: Vector3, color: Color, basis := Basis.IDENTITY) -> void:
	var x := basis.x * size.x * 0.5
	var y := basis.y * size.y * 0.5
	var z := basis.z * size.z * 0.5
	var a := p - x - z
	var b := p + x - z
	var c := p + x + z
	var d := p - x + z
	quad(a - y, b - y, b + y, a + y, color.darkened(0.09))
	quad(b - y, c - y, c + y, b + y, color.darkened(0.24))
	quad(c - y, d - y, d + y, c + y, color)
	quad(d - y, a - y, a + y, d + y, color.darkened(0.31))
	quad(a + y, b + y, c + y, d + y, color.lightened(0.1))
	quad(a - y, b - y, c - y, d - y, color.darkened(0.48))


func rod(a: Vector3, b: Vector3, r: float, color: Color, sides := 6, end_r := -1.0) -> void:
	var axis := (b - a).normalized()
	var side := axis.cross(Vector3.UP if absf(axis.y) < 0.9 else Vector3.RIGHT).normalized()
	var up := axis.cross(side)
	if end_r < 0.0:
		end_r = r
	var prev := side
	for i in sides:
		var angle := TAU * (i + 1) / sides
		var next := side * cos(angle) + up * sin(angle)
		var shade := clampf(0.15 - 0.18 * prev.y + 0.1 * prev.x - 0.12 * prev.z, 0.0, 0.48)
		quad(a + r * prev, a + r * next, b + end_r * next, b + end_r * prev, color.darkened(shade))
		tri(a, a + r * next, a + r * prev, color.darkened(0.18))
		if end_r > 0.0:
			tri(b, b + end_r * prev, b + end_r * next, color)
		prev = next


func build(alpha := false) -> ArrayMesh:
	var mesh := ArrayMesh.new()
	if _points.is_empty():
		return mesh
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = _points
	arrays[Mesh.ARRAY_COLOR] = _colors
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	var mat := StandardMaterial3D.new()
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.vertex_color_use_as_albedo = true
	mat.vertex_color_is_srgb = true
	mat.cull_mode = BaseMaterial3D.CULL_DISABLED
	if alpha:
		mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	mesh.surface_set_material(0, mat)
	return mesh


func place(parent: Node3D, alpha := false) -> MeshInstance3D:
	var instance := MeshInstance3D.new()
	instance.mesh = build(alpha)
	instance.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	parent.add_child(instance)
	return instance
