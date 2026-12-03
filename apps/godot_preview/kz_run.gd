extends RefCounted
const Motion=preload("res://kz_motion.gd")
const Hull=preload("res://hull_trace.gd")
var motion:=Motion.new()
var start:=Vector3.ZERO
var inputs: Array= []
var samples: Array= []
var jumps: Array= []
var airborne: Dictionary= {}

func begin(world: Hull, origin: Vector3, aa: float, cs:=false) -> bool:
	if !motion.reset(world,origin,aa,cs): return false
	start=origin
	inputs.clear()
	samples.clear()
	jumps.clear()
	airborne.clear()
	return true

# Input row: forward, right, yaw radians, pitch radians, jump, duck.
static func valid(command: Variant) -> bool:
	if !(command is Array) or command.size()!=6: return false
	for i in 4:
		if typeof(command[i]) not in [TYPE_FLOAT,TYPE_INT] or !is_finite(float(command[i])): return false
	return absf(command[0])<=1 and absf(command[1])<=1 and absf(command[2])<=TAU and absf(command[3])<=PI/2 and command[4] is bool and command[5] is bool

func advance(command: Array) -> bool:
	if inputs.size()>=Motion.MAX_TICKS or !valid(command): return false
	var before:=motion.pos
	var pre_speed:=Motion.horizontal(motion.vel)
	var on_floor:=motion.grounded
	motion.advance(command[0],command[1],command[2],command[4],command[5])
	if motion.error!="": return false
	inputs.append(command.duplicate())
	samples.append([motion.pos,motion.vel,motion.grounded,motion.ducked,motion.last_contact])
	if on_floor and !motion.grounded:
		airborne={"takeoff":before,"begin_tick":motion.tick-1,"apex_y":before.y,"jump":motion.jumped,
			"pre_speed":pre_speed,"peak_speed":pre_speed}
	if !airborne.is_empty():
		airborne.apex_y=maxf(airborne.apex_y,motion.pos.y)
		airborne.peak_speed=maxf(airborne.peak_speed,Motion.horizontal(motion.vel))
		if motion.landed:
			airborne["landing"]=motion.pos
			airborne["end_tick"]=motion.tick
			airborne["distance_u"]=Motion.horizontal(motion.pos-airborne.takeoff)
			jumps.append(airborne)
			airborne={}
	return true

func digest() -> String:
	var context:=HashingContext.new()
	context.start(HashingContext.HASH_SHA256)
	context.update(var_to_bytes([Motion.profile_hash(motion.air_accel,motion.cs_reference),start,inputs,samples]))
	return context.finish().hex_encode()

static func gold(p: Vector3) -> Array:
	return [-p.z,-p.x,p.y]

func summary() -> Dictionary:
	var out:={"ticks":motion.tick,"tick_ms":10,"position":gold(motion.pos),"velocity":gold(motion.vel),
		"profile_hash":Motion.profile_hash(motion.air_accel,motion.cs_reference),"trajectory_sha256":digest(),"jumps":jumps.size(),
		"grounded":motion.grounded,"ducked":motion.ducked}
	if !jumps.is_empty():
		var j: Dictionary=jumps.back()
		out.last_jump={"takeoff":gold(j.takeoff),"landing":gold(j.landing),"distance_u":j.distance_u,
			"begin_tick":j.begin_tick,"end_tick":j.end_tick,"apex_z":j.apex_y,
			"pre_speed":j.pre_speed,"peak_speed":j.peak_speed,"jump_pressed":j.jump}
	return out
