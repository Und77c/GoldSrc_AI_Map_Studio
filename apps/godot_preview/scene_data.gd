extends Node3D
const SHADER = preload("res://surface.gdshader")
var materials: Array[ShaderMaterial] = []
var markers := Node3D.new()
var section := MeshInstance3D.new()
var models: Array
var planes: Array
var nodes: PackedInt32Array
var clips: PackedInt32Array
var leaves: PackedInt32Array
var models_count := 0
var omissions: Array
var center := Vector3.ZERO
var radius := 64.0
var face_count := 0
var spawn_positions: Array[Vector3] = []

static func v(a: Array) -> Vector3:
	return Vector3(a[0],a[1],a[2])

func image(bytes: PackedByteArray, w: int, h: int, format: Image.Format) -> ImageTexture:
	return ImageTexture.create_from_image(Image.create_from_data(w,h,false,format,bytes))

func load_scene(d: Dictionary) -> bool:
	add_child(markers)
	add_child(section)
	if d.get("format_version") != 1 or d.get("models",[]).is_empty():
		return false
	models = d.models
	models_count = models.size()
	planes = d.planes
	nodes = Marshalls.base64_to_raw(d.nodes).to_int32_array()
	clips = Marshalls.base64_to_raw(d.clipnodes).to_int32_array()
	leaves = Marshalls.base64_to_raw(d.leaves).to_int32_array()
	omissions = d.omissions
	face_count = int(d.faces)
	var model: Dictionary = models[0]
	var a := v(model.bounds_a)
	var b := v(model.bounds_b)
	center = (a+b)*0.5
	radius = maxf(a.distance_to(b)*0.5,16)
	var textures := []
	for entry in d.textures:
		var tex := {}
		if entry.has("indices"):
			var indices := Marshalls.base64_to_raw(entry.indices)
			var palette := Marshalls.base64_to_raw(entry.palette)
			if indices.size()!=int(entry.w)*int(entry.h) or palette.size()!=768:
				return false
			tex.indices = image(indices,int(entry.w),int(entry.h),Image.FORMAT_L8)
			tex.palette = image(palette,256,1,Image.FORMAT_RGB8)
		tex.masked = str(entry.name).begins_with("{")
		textures.append(tex)
	var pages := []
	for encoded in d.atlases:
		var rgb := Marshalls.base64_to_raw(encoded)
		var side := int(d.atlas_size)
		if side!=512 or rgb.size()!=3*side*side:
			return false
		pages.append(image(rgb,side,side,Image.FORMAT_RGB8))
	for s in d.surfaces:
		var slot := int(s.texture)
		var page := int(s.page)
		if slot<0 or slot>=textures.size() or page < -1 or page>=pages.size():
			return false
		var positions := Marshalls.base64_to_raw(s.positions).to_float32_array()
		var uv := Marshalls.base64_to_raw(s.uv).to_float32_array()
		var uv2 := Marshalls.base64_to_raw(s.uv2).to_float32_array()
		var idx := Marshalls.base64_to_raw(s.indices).to_int32_array()
		var n := int(positions.size()/3.0)
		if n==0 or n*3!=positions.size() or uv.size()!=2*n or uv2.size()!=2*n or idx.size()%3 or idx.is_empty():
			return false
		var verts := PackedVector3Array()
		var coords := PackedVector2Array()
		var light_coords := PackedVector2Array()
		verts.resize(n)
		coords.resize(n)
		light_coords.resize(n)
		for i in n:
			verts[i]=Vector3(positions[3*i],positions[3*i+1],positions[3*i+2])
			coords[i]=Vector2(uv[2*i],uv[2*i+1])
			light_coords[i]=Vector2(uv2[2*i],uv2[2*i+1])
		for i in idx:
			if i<0 or i>=n:
				return false
		var arrays := []
		arrays.resize(Mesh.ARRAY_MAX)
		arrays[Mesh.ARRAY_VERTEX]=verts
		arrays[Mesh.ARRAY_TEX_UV]=coords
		arrays[Mesh.ARRAY_TEX_UV2]=light_coords
		arrays[Mesh.ARRAY_INDEX]=idx
		var mesh := ArrayMesh.new()
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES,arrays)
		var mat := ShaderMaterial.new()
		mat.shader=SHADER
		var tex: Dictionary = textures[slot]
		mat.set_shader_parameter("missing",!tex.has("indices"))
		mat.set_shader_parameter("masked",tex.masked)
		mat.set_shader_parameter("lit",page>=0)
		if tex.has("indices"):
			mat.set_shader_parameter("indices",tex.indices)
			mat.set_shader_parameter("palette",tex.palette)
		if page>=0:
			mat.set_shader_parameter("baked",pages[page])
		materials.append(mat)
		var inst := MeshInstance3D.new()
		inst.mesh=mesh
		inst.material_override=mat
		add_child(inst)
	for e in d.entities:
		if e.located:
			if e.classname in ["info_player_start","info_player_deathmatch","info_player_coop"]:
				spawn_positions.append(v(e.position))
			var label := Label3D.new()
			label.text = str(e.classname) + (" · "+str(e.name) if e.name else "")
			label.position=v(e.position)
			label.billboard=BaseMaterial3D.BILLBOARD_ENABLED
			label.pixel_size=0.2
			label.font_size=22
			markers.add_child(label)
	return true

func mode(value: int) -> void:
	for mat in materials:
		mat.set_shader_parameter("mode",value)

# Clip a horizontal polygon against an actual BSP partition in model-local coordinates.
static func half(poly: PackedVector3Array,n: Vector3,dist: float,front: bool) -> PackedVector3Array:
	var out := PackedVector3Array()
	var a := poly[-1]
	var da := n.dot(a)-dist
	for b in poly:
		var db := n.dot(b)-dist
		var in_a := (da>=0.0)==front
		var in_b := (db>=0.0)==front
		if in_a!=in_b:
			out.append(a.lerp(b,da/(da-db)))
		if in_b:
			out.append(b)
		a=b
		da=db
	return out

func slice(model_id: int,hull: int,height: float) -> String:
	section.mesh=null
	if model_id<0 or model_id>=models.size() or hull<0 or hull>3:
		return "Unsupported hull or model"
	var model: Dictionary=models[model_id]
	var origin:=v(model.translation)
	var y:=height-origin.y
	var a:=v(model.bounds_a)
	var b:=v(model.bounds_b)
	# The rectangle clips unbounded contents for display only.
	var low:=a.min(b)-Vector3.ONE*64
	var high:=a.max(b)+Vector3.ONE*64
	var polygon:=PackedVector3Array([Vector3(low.x,y,low.z),Vector3(high.x,y,low.z),
			Vector3(high.x,y,high.z),Vector3(low.x,y,high.z)])
	var tree:= nodes if hull==0 else clips
	var head:=int(model.heads[hull])
	if head<0 and hull>0:
		return "No partition boundary · terminal contents %d" % head
	var stack: Array=[[head,polygon]]
	var verts:=PackedVector3Array()
	var steps:=0
	while !stack.is_empty():
		steps+=1
		if steps>100000 or verts.size()>600000:
			return "Unsupported section complexity or cyclic tree"
		var job: Array=stack.pop_back()
		var id:=int(job[0])
		var poly: PackedVector3Array=job[1]
		if id<0:
			var content:=id
			if hull==0:
				if -1-id>=leaves.size():
					return "Unsupported leaf reference"
				content=leaves[-1-id]
			if content == -2:
				for j in range(1,poly.size()-1):
					verts.append(poly[0]+origin)
					verts.append(poly[j]+origin)
					verts.append(poly[j+1]+origin)
			elif content < -15 or content >= 0:
				return "Unsupported terminal contents %d" % content
			continue
		if 3*id+2>=tree.size():
			return "Unsupported tree reference"
		var plane_id:=tree[3*id]
		if plane_id<0 or plane_id>=planes.size():
			return "Unsupported plane reference"
		var plane: Array=planes[plane_id]
		for side in 2:
			var clipped:=half(poly,v(plane),float(plane[3]),side==0)
			if clipped.size()>=3:
				stack.append([tree[3*id+1+side],clipped])
	if verts.is_empty():
		return "No SOLID contents in section"
	var arrays: Array=[]
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX]=verts
	var mesh:=ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES,arrays)
	var mat:=StandardMaterial3D.new()
	mat.shading_mode=BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.cull_mode=BaseMaterial3D.CULL_DISABLED
	mat.transparency=BaseMaterial3D.TRANSPARENCY_ALPHA
	mat.no_depth_test=true
	mat.albedo_color=Color(0.10,0.92,0.74,0.53)
	section.mesh=mesh
	section.material_override=mat
	return "Green = SOLID · clipped to model bounds + 64 u"
