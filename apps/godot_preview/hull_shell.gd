extends RefCounted
# Convex BSP cells are clipped in model space. Faces on the display box have no
# neighbour and are never emitted. A real face survives only where its opposite
# subtree classifies the same polygon as SOLID.
const EPS:=0.0005
const VISIT_LIMIT:=3000000
const VERTEX_LIMIT:=2400000
var tree: PackedInt32Array
var leaves: PackedInt32Array
var planes: Array[Plane]=[]
var point_hull:=false
var triangles:=PackedVector3Array()
var edges:=PackedVector3Array()
var normals:=PackedVector3Array()
var visits:=0
var polygons:=0
var terminals:=0
var error:=""
var mutex:=Mutex.new()
var cancelled:=false

func cancel() -> void:
	mutex.lock()
	cancelled=true
	mutex.unlock()

func work() -> bool:
	visits+=1
	if visits%128==0:
		mutex.lock()
		var stop:=cancelled
		mutex.unlock()
		if stop: error="Cancelled"
	if visits>VISIT_LIMIT or triangles.size()+edges.size()>VERTEX_LIMIT: error="3D hull exceeds display budget"
	return error==""

static func clean(p: PackedVector3Array) -> PackedVector3Array:
	var out:=PackedVector3Array()
	for v in p:
		if out.is_empty() or out[-1].distance_squared_to(v)>EPS*EPS: out.append(v)
	if out.size()>1 and out[0].distance_squared_to(out[-1])<=EPS*EPS: out.resize(out.size()-1)
	return out

# Split both halves together so the polygons share the same intersection points.
static func split(p: PackedVector3Array,plane: Plane) -> Array:
	var front:=PackedVector3Array()
	var back:=PackedVector3Array()
	var a:=p[-1]
	var da:=plane.distance_to(a)
	for b in p:
		var db:=plane.distance_to(b)
		if (da>EPS and db < -EPS) or (da < -EPS and db>EPS):
			var v:=a.lerp(b,da/(da-db))
			front.append(v)
			back.append(v)
		if db>=-EPS: front.append(b)
		if db<=EPS: back.append(b)
		a=b
		da=db
	return [clean(front),clean(back)]

static func side(p: PackedVector3Array,plane: Plane) -> int:
	var mask:=0
	for v in p:
		var d:=plane.distance_to(v)
		if d>EPS: mask|=1
		if d < -EPS: mask|=2
		if mask==3: break
	return mask

static func face(p: PackedVector3Array, other: int=0, exterior:=Vector3.ZERO) -> Array:
	return [p,other,exterior]

static func box_cells(lo: Vector3,hi: Vector3) -> Array:
	var corners:=PackedVector3Array()
	for i in 8:
		corners.append(Vector3(hi.x if i&1 else lo.x,hi.y if i&2 else lo.y,hi.z if i&4 else lo.z))
	var result: Array=[]
	for ids in [[0,2,6,4],[1,5,7,3],[0,4,5,1],[2,3,7,6],[0,1,3,2],[4,6,7,5]]:
		var p:=PackedVector3Array()
		for i in ids: p.append(corners[i])
		result.append(face(p))
	return result

static func cap(points: PackedVector3Array,n: Vector3) -> PackedVector3Array:
	var unique: Array[Vector3]=[]
	for p in points:
		var found:=false
		for q in unique:
			if p.distance_squared_to(q)<EPS*EPS: found=true;break
		if !found: unique.append(p)
	if unique.size()<3: return PackedVector3Array()
	var center:=Vector3.ZERO
	for p in unique: center+=p
	center/=unique.size()
	var u:=n.cross(Vector3.UP if absf(n.y)<0.9 else Vector3.RIGHT).normalized()
	var v:=n.cross(u)
	unique.sort_custom(func(a: Vector3,b: Vector3):
		var da:=a-center
		var db:=b-center
		return atan2(da.dot(v),da.dot(u))<atan2(db.dot(v),db.dot(u)))
	return PackedVector3Array(unique)

func plane_for(id: int) -> Plane:
	if id*3+2>=tree.size() or tree[id*3]<0 or tree[id*3]>=planes.size():
		error="Invalid hull node or plane"
		return Plane()
	return planes[tree[3*id]]

func content(id: int) -> int:
	if point_hull:
		if -1-id>=leaves.size(): error="Invalid hull 0 leaf";return 0
		id=leaves[-1-id]
	if id>=0 or id < -15: error="Unsupported terminal contents"
	return id

func emit_polygon(poly: PackedVector3Array,n: Vector3,offset: Vector3) -> void:
	var base:=triangles.size()
	for i in range(1,poly.size()-1):
		var orient:=(poly[i]-poly[0]).cross(poly[i+1]-poly[0]).dot(n)
		if absf(orient)<EPS*EPS: continue
		triangles.append(poly[0]+offset)
		triangles.append((poly[i+1] if orient>0 else poly[i])+offset)
		triangles.append((poly[i] if orient>0 else poly[i+1])+offset)
		for k in 3: normals.append(n)
	if triangles.size()==base: return
	polygons+=1
	for i in poly.size():
		edges.append(poly[i]+offset)
		edges.append(poly[(i+1)%poly.size()]+offset)

# 'outward' points from this non-solid cell into the opposite subtree.
func boundary(f: Array,offset: Vector3) -> void:
	var outward: Vector3=f[2]
	if outward==Vector3.ZERO: return
	var stack: Array=[[f[1],f[0]]]
	while !stack.is_empty() and work():
		var task: Array=stack.pop_back()
		var id: int=task[0]
		var poly: PackedVector3Array=task[1]
		if id<0:
			if content(id)==-2: emit_polygon(poly,-outward,offset)
			continue
		var plane:=plane_for(id)
		if error!="": return
		var mask:=side(poly,plane)
		var front:=tree[id*3+1]
		var back:=tree[id*3+2]
		if mask==3:
			var halves:=split(poly,plane)
			if halves[0].size()>=3: stack.append([front,halves[0]])
			if halves[1].size()>=3: stack.append([back,halves[1]])
		else:
			# Evaluate coincident nodes on the opposite infinitesimal side.
			stack.append([front if mask==1 or (mask==0 and plane.normal.dot(outward)>0) else back,poly])

func model_shell(model: Dictionary,offset: Vector3,hull: int) -> void:
	var head:=int(model.heads[hull])
	if head<0:
		content(head)
		terminals+=1
		return
	var a:=Vector3(model.bounds_a[0],model.bounds_a[1],model.bounds_a[2])
	var b:=Vector3(model.bounds_b[0],model.bounds_b[1],model.bounds_b[2])
	var cells: Array=[[head,box_cells(a.min(b)-Vector3.ONE*128,b.max(a)+Vector3.ONE*128)]]
	while !cells.is_empty() and work():
		var task: Array=cells.pop_back()
		var id: int=task[0]
		var faces: Array=task[1]
		if id<0:
			if content(id)!=-2:
				for f in faces: boundary(f,offset)
			continue
		var plane:=plane_for(id)
		if error!="": return
		var front:=tree[3*id+1]
		var back:=tree[3*id+2]
		var masks:=PackedByteArray()
		var combined:=0
		for f in faces:
			var mask:=side(f[0],plane)
			masks.append(mask)
			combined|=mask
		if combined!=3:
			cells.append([back if combined==2 else front,faces])
			continue
		var positive: Array=[]
		var negative: Array=[]
		var rim:=PackedVector3Array()
		for i in faces.size():
			var f: Array=faces[i]
			var poly: PackedVector3Array=f[0]
			if masks[i]==3:
				var halves:=split(poly,plane)
				if halves[0].size()>=3: positive.append(face(halves[0],f[1],f[2]))
				if halves[1].size()>=3: negative.append(face(halves[1],f[1],f[2]))
				poly=halves[0]
			elif masks[i]==1: positive.append(f)
			elif masks[i]==2: negative.append(f)
			for v in poly:
				if absf(plane.distance_to(v))<=EPS*2: rim.append(v)
		var divider:=cap(rim,plane.normal)
		if divider.size()<3:
			error="Numerically degenerate hull partition"
			return
		positive.append(face(divider,back,-plane.normal))
		negative.append(face(divider,front,plane.normal))
		cells.append([front,positive])
		cells.append([back,negative])

func build(data: Dictionary,hull: int,instances: Array) -> Dictionary:
	point_hull=hull==0
	tree=data.nodes if point_hull else data.clips
	leaves=data.leaves
	for row in data.planes:
		planes.append(Plane(Vector3(row[0],row[1],row[2]),float(row[3])).normalized())
	for entry in instances:
		if error!="": break
		model_shell(data.models[entry[0]],entry[1],hull)
	if error!="": return {"error":error}
	return {"error":"","points":triangles,"normals":normals,"edges":edges,"polygons":polygons,"terminals":terminals}
