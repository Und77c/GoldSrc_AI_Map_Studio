extends RefCounted
# Positions and normals use the viewer basis, one unit = one GoldSrc unit.
const SKIN := 0.03125
const MAX_VISITS := 65536
var planes: Array[Plane] = []
var clips: PackedInt32Array
var bodies: Array[Dictionary] = []
var omitted := 0

func configure(scene, entities: Array) -> void:
	clips = scene.clips
	planes.clear()
	bodies.clear()
	omitted = 0
	for row in scene.planes:
		var normal := Vector3(row[0],row[1],row[2])
		planes.append(Plane(normal, float(row[3])).normalized())
	add_body(scene.models[0],Vector3.ZERO,0)
	for entity in entities:
		var id := int(entity.model)
		if id <= 0: continue
		if entity.get("static_wall",false):
			var o: Array = entity.instance_origin
			add_body(scene.models[id],Vector3(o[0],o[1],o[2]),id)
		else:
			omitted += 1

func add_body(model: Dictionary, origin: Vector3, id: int) -> void:
	var a: Array = model.bounds_a
	var b: Array = model.bounds_b
	var bound_a := Vector3(a[0],a[1],a[2])+origin
	var bound_b := Vector3(b[0],b[1],b[2])+origin
	# Clip hulls are already expanded. Grow the broad phase only.
	var padding := Vector3(17,37,17)
	bodies.append({"heads":model.heads,"origin":origin,"id":id,
		"low":bound_a.min(bound_b)-padding,"high":bound_a.max(bound_b)+padding})

func sweep(start: Vector3, end: Vector3, hull: int) -> Dictionary:
	var best := {"fraction":1.0,"position":end,"normal":Vector3.ZERO,"solid":false,"hit":false,"model":-1,"error":""}
	if bodies.is_empty() or hull not in [1,3] or !start.is_finite() or !end.is_finite():
		best.error="Invalid sweep or missing player hull"
		return best
	var low := start.min(end)
	var high := start.max(end)
	for body in bodies:
		if body.id != 0:
			var lo: Vector3=body.low
			var hi: Vector3=body.high
			if low.x>hi.x or low.y>hi.y or low.z>hi.z or high.x<lo.x or high.y<lo.y or high.z<lo.z:
				continue
		var head := int(body.heads[hull])
		if head<0:
			best.error="Model %d hull %d has no collision partitions" % [body.id,hull]
			return best
		var local: Vector3=start-body.origin
		_scan(head,local,end-start,body.id,best)
		if best.solid or best.error!="": break
	if best.hit:
		var fraction: float=best.fraction
		var approach: float=-best.normal.dot(end-start)
		if approach>0:
			fraction=maxf(0.0,fraction-SKIN/approach)
		best.position=start.lerp(end,fraction)
		best.travel=fraction
	return best

# Partition [0,1] into ordered contents intervals. Carry the outward plane of each
# far interval, including through intermediate EMPTY leaves. Never sample over a thin wall.
func _scan(head: int, start: Vector3, motion: Vector3, model: int, best: Dictionary,
		point_leaves:=PackedInt32Array(), solid_only:=false) -> void:
	var stack: Array=[[head,0.0,1.0,Vector3.ZERO]]
	var visits := 0
	while !stack.is_empty():
		visits+=1
		if visits>MAX_VISITS:
			best.error="Collision traversal budget exceeded"
			return
		var span: Array=stack.pop_back()
		var id: int=span[0]
		var a: float=span[1]
		var b: float=span[2]
		var entry: Vector3=span[3]
		if best.hit and a>=float(best.fraction): continue
		if id<0:
			if !point_leaves.is_empty():
				if -1-id>=point_leaves.size(): best.error="Invalid hull 0 leaf";return
				id=point_leaves[-1-id]
			if id == -1 or (solid_only and id < -2 and id >= -15): continue
			if id != -2:
				best.error="Unsupported BSP contents %d" % id
				return
			best.fraction=a
			best.normal=entry
			best.hit=true
			best.model=model
			best.solid=entry==Vector3.ZERO
			return
		if 3*id+2>=clips.size() or clips[3*id]<0 or clips[3*id]>=planes.size():
			best.error="Invalid collision tree"
			return
		var plane:=planes[clips[3*id]]
		var da:=plane.distance_to(start+a*motion)
		var db:=plane.distance_to(start+b*motion)
		var side:=int(da<0)
		var near_child:=clips[3*id+1+side]
		if (da<0)==(db<0):
			stack.append([near_child,a,b,entry])
			continue
		var cross:=lerpf(a,b,clampf(da/(da-db),0.0,1.0))
		stack.append([clips[3*id+2-side],cross,b,plane.normal if side==0 else -plane.normal])
		stack.append([near_child,a,cross,entry])
