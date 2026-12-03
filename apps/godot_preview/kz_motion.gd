extends RefCounted
const Hull=preload("res://hull_trace.gd")
const DT:=0.01
const WALKABLE:=0.7
const STEP:=18.0
const GRAVITY:=800.0
const JUMP:=268.3281573
const MAX_SPEED:=250.0
const ACCEL:=10.0
const FRICTION:=4.0
const STOP_SPEED:=75.0
const AIR_CAP:=30.0
const MAX_TICKS:=12000
var world: Hull
var air_accel:=10.0
var pos:=Vector3.ZERO
var vel:=Vector3.ZERO
var grounded:=false
var ducked:=false
var jump_down:=false
var tick:=0
var error:=""
var ground_normal:=Vector3.UP
var jumped:=false
var landed:=false
var last_contact:=Vector3.ZERO
var cs_reference:=false
var stamina_ms:=0.0
var duck_ticks:=0
var eye_height:=28.0

static func profile(aa: float, cs:=false) -> Dictionary:
	var result:={"algorithm":"gams-kz-1","tick_ms":10,"gravity":GRAVITY,"jump_impulse":JUMP,"max_speed":MAX_SPEED,
		"acceleration":ACCEL,"air_acceleration":aa,"air_cap":AIR_CAP,"friction":FRICTION,"stop_speed":STOP_SPEED,
		"step_height":STEP,"walkable_y":WALKABLE,"standing_hull":1,"duck_hull":3,"skin":Hull.SKIN}
	if cs:
		result.merge({"algorithm":"cs-pm-100hz-v1","jump_stamina_ms":1315.789429,"stamina_rate":0.00019,
			"duck_ms":400,"duck_speed":0.333,"standing_eye":17,"duck_eye":12,
			"bhop_speed_factor":1.2,"bhop_crop":0.8},true)
	return result

static func profile_hash(aa: float, cs:=false) -> String:
	return JSON.stringify(profile(aa,cs),"",true,true).sha256_text()

func reset(tree: Hull, start: Vector3, aa: float, cs:=false) -> bool:
	cs_reference=cs
	stamina_ms=0
	duck_ticks=0
	eye_height=17 if cs else 28
	world=tree
	pos=start
	vel=Vector3.ZERO
	air_accel=aa
	grounded=false
	ducked=false
	jump_down=false
	tick=0
	error=""
	jumped=false
	landed=false
	last_contact=Vector3.ZERO
	ground_normal=Vector3.UP
	if aa not in [10.0,100.0]:
		error="Unsupported air acceleration profile"
		return false
	var placement:=trace(pos,pos)
	if placement.solid: error="Start position is inside SOLID"
	if error=="": ground()
	return error==""

func trace(a: Vector3,b: Vector3) -> Dictionary:
	var result:=world.sweep(a,b,3 if ducked else 1)
	if result.error!="": error=result.error
	elif result.solid: error="Player hull starts inside SOLID"
	return result

func ground() -> void:
	grounded=false
	ground_normal=Vector3.UP
	if vel.y>0.01: return
	var hit:=trace(pos,pos-Vector3.UP*2.0)
	if hit.hit and !hit.solid and hit.normal.y>=WALKABLE:
		grounded=true
		pos=hit.position
		ground_normal=hit.normal
		vel.y=0.0

func stance(want_duck: bool) -> void:
	if want_duck==ducked: return
	var next:=pos
	if grounded: next.y+= -18.0 if want_duck else 18.0
	var fit:=world.sweep(next,next,3 if want_duck else 1)
	if fit.error!="":
		error=fit.error
	elif !fit.solid:
		ducked=want_duck
		pos=next

func slide(origin: Vector3, velocity: Vector3) -> Dictionary:
	var p:=origin
	var v:=velocity
	var remaining:=DT
	var normals: Array[Vector3]=[]
	var contact:=Vector3.ZERO
	for bump in 4:
		if v.length_squared()<0.00001: break
		var hit:=trace(p,p+v*remaining)
		if error!="": break
		p=hit.position
		if !hit.hit: break
		var used: float=hit.travel if cs_reference else hit.fraction
		remaining*=1.0-used
		contact=hit.normal
		normals.append(contact)
		var found:=false
		for n in normals:
			var candidate:=v.slide(n) if v.dot(n)<0 else v
			var clear:=true
			for other in normals:
				if candidate.dot(other)<-0.001: clear=false
			if clear:
				v=candidate
				found=true
				break
		if !found:
			v=Vector3.ZERO
			if normals.size()==2:
				var crease:=normals[0].cross(normals[1]).normalized()
				v=crease*velocity.dot(crease)
		if v.dot(velocity)<=0.0:
			v=Vector3.ZERO
			break
	return {"p":p,"v":v,"normal":contact}

static func horizontal(v: Vector3) -> float:
	return Vector2(v.x,v.z).length()

func step_move() -> void:
	var begin:=pos
	var original:=vel
	var chosen:=slide(begin,original)
	if error!="" : return
	if grounded and chosen.normal!=Vector3.ZERO and (cs_reference or chosen.normal.y<WALKABLE) and horizontal(original)>0:
		var rise:=STEP if cs_reference else STEP+Hull.SKIN
		var up:=trace(begin,begin+Vector3.UP*rise)
		if error=="" and up.position.y>begin.y+Hull.SKIN:
			var raised:=slide(up.position,original)
			var down:=trace(raised.p,raised.p-Vector3.UP*(STEP if cs_reference else STEP+2.0*Hull.SKIN))
			if down.hit and down.normal.y>=WALKABLE and down.position.y<=begin.y+STEP+Hull.SKIN and horizontal(down.position-begin)>horizontal(chosen.p-begin):
				chosen=raised
				chosen.p=down.position
	pos=chosen.p
	vel=chosen.v
	last_contact=chosen.normal

# yaw = 0 faces GoldSrc +X (viewer -Z); positive yaw turns left.
func advance(forward: float, right: float, yaw: float, jump: bool, duck: bool) -> void:
	if error!="": return
	var old_pos:=pos
	var old_vel:=vel
	var was_grounded:=grounded
	var old_duck:=ducked
	var slow_duck:=duck or ducked or duck_ticks>0
	if cs_reference:
		stamina_ms=maxf(0,stamina_ms-10)
		duck_ticks=mini(41,duck_ticks+1) if duck else 0
		stance(duck and (ducked or !grounded or duck_ticks>=41))
		var phase:=clampf((duck_ticks-1)/40.0,0,1)
		eye_height=12.0 if ducked else lerpf(17,-6,smoothstep(0,1,phase))
	else:
		stance(duck)
		eye_height=12 if ducked else 28
	jumped=grounded and jump and !jump_down
	landed=false
	jump_down=jump
	if jumped:
		grounded=false
		if cs_reference:
			# PM checks the full speed after its first half-gravity update.
			var speed_before_jump:=(vel-Vector3.UP*(GRAVITY*DT*0.5)).length()
			if speed_before_jump>MAX_SPEED*1.2:
				vel*=MAX_SPEED*1.2*0.8/speed_before_jump
		vel.y=JUMP
		if cs_reference:
			vel.y*=1.0-stamina_ms*0.00019
			stamina_ms=1315.789429
	if grounded:
		var speed:=horizontal(vel)
		if speed>0:
			var scale:=maxf(0.0,speed-maxf(speed,STOP_SPEED)*FRICTION*DT)/speed
			vel.x*=scale
			vel.z*=scale
		if cs_reference:
			var recovery:=1.0-stamina_ms*0.00019
			vel.x*=recovery
			vel.z*=recovery
	var wish:=Vector3(right,0,-forward).limit_length(1.0).rotated(Vector3.UP,yaw)
	var direction:=wish.normalized()
	var wish_speed:=wish.length()*MAX_SPEED
	if cs_reference and slow_duck: wish_speed*=0.333
	elif !cs_reference and ducked and grounded: wish_speed/=3.0
	var cap:=wish_speed if grounded else minf(wish_speed,AIR_CAP)
	var gain:=minf(cap-vel.dot(direction),(ACCEL if grounded else air_accel)*wish_speed*DT)
	if gain>0: vel+=direction*gain
	if cs_reference and grounded and horizontal(vel)<1.0:
		vel.x=0.0
		vel.z=0.0
	if grounded:
		# Follow the supporting plane without building vertical speed on flat land.
		vel.y=0.0 if cs_reference else -(ground_normal.x*vel.x+ground_normal.z*vel.z)/ground_normal.y
	else:
		vel.y-=GRAVITY*DT*0.5
	step_move()
	# A falling sweep may project the velocity uphill on contact. Categorize the
	# supporting plane before that artificial positive Y masks a landing.
	if grounded or (old_vel.y<=0.0 and !jumped and last_contact.y>=WALKABLE): vel.y=0.0
	ground()
	if !grounded: vel.y-=GRAVITY*DT*0.5
	if error!="":
		pos=old_pos
		vel=old_vel
		ducked=old_duck
		grounded=was_grounded
		return
	landed=!was_grounded and grounded
	tick+=1
