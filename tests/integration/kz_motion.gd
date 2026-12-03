extends SceneTree
const Hull=preload("res://hull_trace.gd")
const Motion=preload("res://kz_motion.gd")
const Run=preload("res://kz_run.gd")
const Player=preload("res://kz_player.gd")
const Scene=preload("res://scene_data.gd")
var failures: Array[String]=[]
var checks:=0

func expect(ok: bool, description: String) -> void:
	checks+=1
	if !ok:
		failures.append(description)
		printerr("FAIL ",description)

func node(tree: Hull, normal: Vector3, distance: float, front: int, back: int) -> int:
	var i:=int(tree.clips.size()/3)
	tree.clips.append_array(PackedInt32Array([tree.planes.size(),front,back]))
	tree.planes.append(Plane(normal.normalized(),distance))
	return i

func flat(tree: Hull, top: float) -> int:
	return node(tree,Vector3.UP,top,-1,-2)

func bind_world(tree: Hull, stand: int, duck: int) -> void:
	tree.add_body({"heads":[-1,stand,-1,duck],"bounds_a":[-1024,-256,-1024],"bounds_b":[1024,256,1024]},Vector3.ZERO,0)

func ground_tree() -> Hull:
	var t:=Hull.new()
	bind_world(t,flat(t,36),flat(t,18))
	return t

func tests() -> void:
	var t:=Hull.new()
	var far:=node(t,Vector3.RIGHT,5.25,-1,-2)
	var wall:=node(t,Vector3.RIGHT,5,far,-1)
	bind_world(t,wall,wall)
	var hit:=t.sweep(Vector3(-100,0,0),Vector3(100,0,0),1)
	expect(hit.hit and !hit.solid and absf(hit.fraction-0.525)<0.00001 and hit.normal==Vector3.LEFT,"continuous sweep of 0.25u thin wall")
	expect(t.sweep(Vector3(100,0,0),Vector3(-100,0,0),1).normal==Vector3.RIGHT,"reverse sweep")
	expect(t.sweep(Vector3(5.1,0,0),Vector3(5.1,0,0),1).solid,"embedded start")
	expect(!t.sweep(Vector3.ZERO,Vector3(0,100,0),1).hit,"parallel clear")
	expect(t.sweep(Vector3.ZERO,Vector3.ONE,0).error!="","invalid hull")
	t=ground_tree()
	var body:=node(t,Vector3.RIGHT,0,-2,-1)
	t.add_body({"heads":[0,body,0,body],"bounds_a":[0,0,-2],"bounds_b":[2,80,2]},Vector3(50,0,0),7)
	hit=t.sweep(Vector3(0,42,0),Vector3(80,42,0),1)
	expect(hit.model==7 and absf(hit.position.x-49.96875)<0.001,"translated static submodel sweep")
	var unknown:=Hull.new()
	bind_world(unknown,-1,-1)
	expect(unknown.sweep(Vector3.ZERO,Vector3.ONE,3).error!="","missing collision head fails closed")
	t=Hull.new()
	var floor1:=flat(t,36)
	var floor3:=flat(t,18)
	# Beyond x=32, stand cannot fit under the roof; duck center may be 18..30.
	var roof3:=node(t,Vector3.UP,30,-2,floor3)
	bind_world(t,node(t,Vector3.RIGHT,32,-2,floor1),node(t,Vector3.RIGHT,32,roof3,floor3))
	var m:=Motion.new()
	expect(m.reset(t,Vector3(0,36.1,0),10),"reset above floor")
	for i in 85: m.advance(0,1,0,false,true)
	expect(m.error=="" and m.ducked and m.pos.x>40 and absf(m.pos.y-18)<0.1,"grounded crouch enters low roof")
	m.advance(0,0,0,false,false)
	expect(m.ducked and !t.sweep(m.pos,m.pos,3).solid,"blocked un-duck keeps old hull")
	for i in 150: m.advance(0,-1,0,false,true)
	m.advance(0,0,0,false,false)
	expect(!m.ducked and absf(m.pos.y-36)<0.1,"stand up outside roof")
	t=ground_tree()
	m.reset(t,Vector3(0,100,0),10)
	m.advance(0,0,0,false,true)
	expect(m.ducked and absf(m.pos.y-99.96)<0.01,"air crouch preserves center apart from gravity")
	m.advance(0,0,0,false,false)
	expect(!m.ducked and m.pos.y<100,"airborne stand adds no vertical displacement")
	t=Hull.new()
	bind_world(t,node(t,Vector3.UP,58,-2,flat(t,36)),node(t,Vector3.UP,76,-2,flat(t,18)))
	m.reset(t,Vector3(0,36.1,0),10)
	var top:=m.pos.y
	for i in 100:
		m.advance(0,0,0,i==0,false)
		top=maxf(top,m.pos.y)
	expect(m.grounded and m.error=="" and top>57.8 and top<=58.0,"jump hits ceiling and lands on floor")
	for rise in [16.0,24.0]:
		t=Hull.new()
		var step1:=node(t,Vector3.RIGHT,20,flat(t,36+rise),flat(t,36))
		var step3:=node(t,Vector3.RIGHT,20,flat(t,18+rise),flat(t,18))
		bind_world(t,step1,step3)
		m.reset(t,Vector3(0,36.1,0),10)
		for i in 70: m.advance(0,1,0,false,false)
		if rise<18:
			expect(m.error=="" and m.pos.x>30 and absf(m.pos.y-52)<0.1,"16u step climbed")
		else:
			expect(m.error=="" and m.pos.x<=20 and absf(m.pos.y-36)<0.1,"24u step blocks")
	t=Hull.new()
	var normal:=Vector3(-0.5,1,0).normalized()
	bind_world(t,node(t,normal,36*normal.y,-1,-2),node(t,normal,18*normal.y,-1,-2))
	m.reset(t,Vector3(0,36.1,0),10)
	for i in 80: m.advance(0,1,0,false,false)
	expect(m.grounded and m.pos.x>50 and absf(m.pos.y-0.5*m.pos.x-36)<0.1,"walkable ramp ascent")
	for i in 160: m.advance(0,-1,0,false,false)
	expect(m.grounded and absf(m.pos.y-0.5*m.pos.x-36)<0.1,"walkable ramp descent")
	t=Hull.new()
	var steep:=Vector3(-1,0.35,0).normalized()
	bind_world(t,node(t,steep,0,-1,-2),node(t,steep,0,-1,-2))
	m.reset(t,Vector3(-0.1,0,0),10)
	for i in 24: m.advance(0,0,0,false,false)
	expect(!m.grounded and m.pos.y<0 and m.error=="","steep ramp stays airborne and slides")
	t=Hull.new()
	var border:=node(t,Vector3.RIGHT,32,-2,flat(t,36))
	bind_world(t,node(t,Vector3.BACK,40,-2,border),border)
	m.reset(t,Vector3(0,36.1,0),10)
	for i in 40: m.advance(-1,1,0,false,false)
	expect(m.pos.x<=32 and m.pos.z<=40 and m.pos.x>31.9 and m.pos.z>39.9,"slides along wall and stops in corner")
	for i in 25: m.advance(0,-1,0,false,false)
	expect(m.pos.x<0 and m.error=="","can move away from contact")
	t=ground_tree()
	m.reset(t,Vector3(0,36.1,0),10)
	for i in 100: m.advance(1,0,0,false,false)
	expect(is_equal_approx(Motion.horizontal(m.vel),250),"ground acceleration saturates at profile maxspeed")
	for i in 100: m.advance(0,0,0,false,false)
	expect(m.vel.length()<0.001,"friction comes to rest")
	var one:=Run.new()
	var two:=Run.new()
	var start:=Vector3(0,36.1,0)
	one.begin(t,start,10)
	two.begin(t,start,10)
	for i in 160:
		var cmd:=[1.0,0.0,0.0,0.0,i>=50,false]
		if i>50 and i<100: cmd=[0.0,1.0,-(i-50)*0.012,0.0,true,false]
		one.advance(cmd)
		two.advance(cmd)
	expect(one.jumps.size()==1,"jump requires a fresh press; held jump does not auto-bhop")
	expect(one.samples==two.samples and one.digest()==two.digest(),"same input/profile reproduces all states and hash")
	if !one.jumps.is_empty():
		var j: Dictionary=one.jumps[0]
		expect(j.apex_y-j.takeoff.y>44 and j.apex_y-j.takeoff.y<46,"jump apex in analytic 45u envelope")
		expect(j.end_tick-j.begin_tick>=65 and j.end_tick-j.begin_tick<=68,"flight duration near analytic 0.67s")
		expect(j.distance_u>130 and one.samples[60][1].x>0,"air strafe changes lateral velocity and landing")
		print("Measured synthetic jump ",JSON.stringify(one.summary()))
	expect(Motion.profile_hash(10)!=Motion.profile_hash(100),"distinct parameter fingerprints")
	var bunny:=Run.new()
	bunny.begin(t,start,10)
	for i in 150:
		bunny.advance([1.0,0.0,0.0,0.0,i==0 or i==68,false])
	expect(bunny.jumps.size()==2 and bunny.jumps[1].begin_tick==68,"released and re-pressed jump starts a second flight")
	var gap:=Hull.new()
	# A 32u pit between two flat platforms. Center-space roots already include hull expansion.
	var lower:=flat(gap,-92)
	var upper:=flat(gap,36)
	var across:=node(gap,Vector3.FORWARD,100,upper,lower)
	var ledge:=node(gap,Vector3.FORWARD,68,across,upper)
	bind_world(gap,ledge,ledge)
	var walk:=Run.new()
	walk.begin(gap,start,10)
	for i in 110: walk.advance([1,0,0,0,false,false])
	expect(!walk.jumps.is_empty() and !walk.jumps[0].jump and walk.jumps[0].landing.y<0,"walking off an edge records a lower landing")
	var leap:=Run.new()
	leap.begin(gap,start,10)
	for i in 120: leap.advance([1,0,0,0,i==28,false])
	expect(leap.jumps.size()==1 and leap.jumps[0].landing.z < -100 and leap.jumps[0].landing.y>35,"jump reaches far platform over same gap")
	var slow:=Motion.new()
	var fast:=Motion.new()
	slow.reset(t,Vector3(0,64,0),10)
	fast.reset(t,Vector3(0,64,0),100)
	slow.advance(1,0,0,false,false)
	fast.advance(1,0,0,false,false)
	expect(Motion.horizontal(slow.vel)==25 and Motion.horizontal(fast.vel)==30,"air acceleration and 30u projected cap")
	# Run the actual record, capture exit and playback controls independent of keyboard timing.
	var s:=Scene.new()
	root.add_child(s)
	s.add_child(s.markers)
	s.add_child(s.section)
	s.spawn_positions.append(start)
	var pl:=Player.new()
	var ui:=VBoxContainer.new()
	root.add_child(ui)
	var cam:=Camera3D.new()
	root.add_child(cam)
	pl.controls(ui,cam)
	s.planes=[[0,1,0,36],[0,1,0,18]]
	s.clips=PackedInt32Array([0,-1,-2,1,-1,-2])
	s.models=[{"heads":[0,0,0,1],"bounds_a":[-200,0,-200],"bounds_b":[200,200,200]}]
	pl.bind(s,[])
	pl.start_button.pressed.emit()
	var press:=InputEventKey.new()
	press.physical_keycode=KEY_W
	press.pressed=true
	Input.parse_input_event(press)
	Input.flush_buffered_events()
	var look:=InputEventMouseMotion.new()
	look.relative=Vector2(40,10)
	pl.input(look)
	for i in 15: pl.physics()
	press=press.duplicate()
	press.pressed=false
	Input.parse_input_event(press)
	Input.flush_buffered_events()
	expect(pl.run.motion.pos.distance_to(start)>5 and pl.run.inputs[0][2]!=0,"first person W and mouse look feed recorded ticks")
	var escape:=InputEventKey.new()
	escape.keycode=KEY_ESCAPE
	escape.pressed=true
	pl.input(escape)
	expect(pl.run.samples.size()==15 and !pl.replay_button.disabled and pl.trail.mesh!=null,"first person recording produces a visible trail")
	pl.replay_button.pressed.emit()
	for i in 15: pl.physics()
	expect(!pl.replay and "verified" in pl.status.text,"interactive playback checks recorded states")
	pl.bind(null,[])
	expect(!pl.run and pl.start_button.disabled,"snapshot close invalidates recording")

func _initialize() -> void:
	call_deferred("run_tests")

func run_tests() -> void:
	tests()
	print("KZ checks: ",checks," failures: ",failures.size())
	if failures.is_empty() and checks>=25:
		print("KZ_TESTS_PASSED")
		quit(0)
	else: quit(1)
