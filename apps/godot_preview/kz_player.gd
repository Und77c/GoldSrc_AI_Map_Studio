extends RefCounted
const Scene=preload("res://scene_data.gd")
const Hull=preload("res://hull_trace.gd")
const Motion=preload("res://kz_motion.gd")
const Run=preload("res://kz_run.gd")
var scene: Scene
var world: Hull
var cam: Camera3D
var status:=Label.new()
var start_button:=Button.new()
var replay_button:=Button.new()
var profile_choice:=OptionButton.new()
var rules:=OptionButton.new()
var start_choice:=OptionButton.new()
var run: Run
var replay: Run
var trail: MeshInstance3D
var playing:=false
var angle:=0.0
var pitch:=0.0
var spawn:=0
var return_pose:=Transform3D.IDENTITY
var running_id:=""
var external: Run

func controls(layout: VBoxContainer, camera: Camera3D) -> void:
	cam=camera
	var row:=HBoxContainer.new()
	layout.add_child(row)
	start_button.text="First person · Record"
	start_button.disabled=true
	row.add_child(start_button)
	start_button.pressed.connect(begin)
	for aa in [10,100]: profile_choice.add_item("Air accel %d" % aa,aa)
	row.add_child(profile_choice)
	rules.add_item("CS 1.6 · DLL reference")
	rules.add_item("P3.2 legacy")
	row.add_child(rules)
	start_choice.add_item("Selected spawn")
	start_choice.add_item("Free camera")
	row.add_child(start_choice)
	replay_button.text="Replay trajectory"
	replay_button.disabled=true
	row.add_child(replay_button)
	replay_button.pressed.connect(begin_replay)
	layout.add_child(status)
	status.autowrap_mode=TextServer.AUTOWRAP_WORD_SMART
	status.custom_minimum_size.x=460

func bind(next: Scene, entities: Array) -> void:
	stop()
	run=null
	external=null
	running_id=""
	world=null
	scene=next
	trail=null
	spawn=0
	start_button.disabled=scene==null
	replay_button.disabled=true
	status.text=""
	if scene:
		start_choice.select(1 if scene.spawn_positions.is_empty() else 0)
		world=Hull.new()
		world.configure(scene,entities)
		trail=MeshInstance3D.new()
		scene.add_child(trail)
		status.text="100 Hz · dry movement · %d brush entities excluded" % world.omitted

func begin() -> void:
	if !scene: return
	if playing or replay: stop()
	var candidate:=Run.new()
	# Place the standing hull center at the active profile's eye offset.
	var origin:=cam.position-Vector3.UP*(17 if rules.selected==0 else 28)
	if start_choice.selected==0 and !scene.spawn_positions.is_empty():
		origin=scene.spawn_positions[spawn%scene.spawn_positions.size()]
	var aa:=float(profile_choice.get_selected_id())
	if !candidate.begin(world,origin,aa,rules.selected==0):
		status.text=candidate.motion.error+" · choose another spawn or position the free camera"
		return
	return_pose=cam.transform
	run=candidate
	trail.mesh=null
	playing=true
	angle=wrapf(cam.rotation.y,-PI,PI)
	pitch=clampf(cam.rotation.x,-1.54,1.54)
	Input.mouse_mode=Input.MOUSE_MODE_CAPTURED
	replay_button.disabled=true
	camera_at(run.motion)
	status.text="WASD move · Space jump · Ctrl duck · Esc stop"

func begin_replay() -> void:
	if !run or run.inputs.is_empty(): return
	if playing or replay: stop()
	var candidate:=Run.new()
	if !candidate.begin(world,run.start,run.motion.air_accel,run.motion.cs_reference):
		status.text=candidate.motion.error
		return
	return_pose=cam.transform
	replay=candidate
	replay_button.disabled=true

func stop(reason: String="") -> void:
	if !playing and !replay: return
	playing=false
	replay=null
	Input.mouse_mode=Input.MOUSE_MODE_VISIBLE
	cam.transform=return_pose
	replay_button.disabled=!run or run.samples.is_empty()
	if run:
		draw(run)
		var distance: String=""
		if !run.jumps.is_empty():
			var j: Dictionary=run.jumps.back()
			distance=" · %.2f u (center) · %d ms · pre %.1f / peak %.1f u/s" % [j.distance_u,(j.end_tick-j.begin_tick)*10,j.pre_speed,j.peak_speed]
		status.text="%d ticks · %d completed flights%s · %s %s" % [run.inputs.size(),run.jumps.size(),distance,profile_label(run.motion),reason]

func camera_at(state: Motion) -> void:
	cam.position=state.pos+Vector3.UP*state.eye_height
	cam.rotation=Vector3(pitch,angle,0)

func profile_label(state: Motion) -> String:
	return "CS DLL · dry / 10 ms" if state.cs_reference else "P3.2 · uncalibrated"

func input(e: InputEvent) -> bool:
	if !playing and !replay: return false
	if e is InputEventKey and e.keycode==KEY_ESCAPE and e.pressed:
		stop()
	elif playing and e is InputEventMouseMotion:
		angle=wrapf(angle-e.relative.x*0.0025,-PI,PI)
		pitch=clampf(pitch-e.relative.y*0.0025,-1.54,1.54)
		camera_at(run.motion)
	return true

func physics() -> void:
	if !playing and !replay: return
	var current:=run if playing else replay
	var cmd: Array
	if playing:
		var f:=int(Input.is_physical_key_pressed(KEY_W))-int(Input.is_physical_key_pressed(KEY_S))
		var r:=int(Input.is_physical_key_pressed(KEY_D))-int(Input.is_physical_key_pressed(KEY_A))
		cmd=[float(f),float(r),angle,pitch,Input.is_physical_key_pressed(KEY_SPACE),Input.is_physical_key_pressed(KEY_CTRL)]
	else:
		cmd=run.inputs[replay.motion.tick]
		angle=cmd[2]
		pitch=cmd[3]
	if !current.advance(cmd):
		stop(current.motion.error if current.motion.error!="" else "Recording limit reached")
		return
	camera_at(current.motion)
	if replay and replay.samples.back()!=run.samples[replay.motion.tick-1]:
		stop("Replay diverged at tick %d" % current.motion.tick)
		return
	if replay and current.motion.tick==run.samples.size():
		stop("Replay verified tick by tick")
		return
	if current.motion.tick%5==0:
		var state:=current.motion
		var posture:="duck" if state.ducked else "stand"
		status.text="Tick %d · %.1f u/s · %s / %s · Esc stop · %s" % [state.tick,Motion.horizontal(state.vel),posture,"ground" if state.grounded else "air",profile_label(state)]
		if !current.jumps.is_empty(): status.text+=" · last %.2f u" % current.jumps.back().distance_u

func draw(record: Run) -> void:
	if !trail or record.samples.is_empty(): return
	var mesh:=ImmediateMesh.new()
	var mat:=StandardMaterial3D.new()
	mat.shading_mode=BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.vertex_color_use_as_albedo=true
	mat.no_depth_test=true
	mesh.surface_begin(Mesh.PRIMITIVE_LINE_STRIP,mat)
	mesh.surface_set_color(Color.WHITE)
	mesh.surface_add_vertex(record.start)
	for s in record.samples:
		mesh.surface_set_color(Color.AQUAMARINE if s[2] else Color.ORANGE)
		mesh.surface_add_vertex(s[0])
	mesh.surface_end()
	if !record.jumps.is_empty():
		mesh.surface_begin(Mesh.PRIMITIVE_LINES,mat)
		for flight in record.jumps:
			for key in ["takeoff","landing"]:
				var p: Vector3=flight[key]
				mesh.surface_set_color(Color.LIME_GREEN if key=="takeoff" else Color.DEEP_SKY_BLUE)
				mesh.surface_add_vertex(p-Vector3.UP*5)
				mesh.surface_add_vertex(p+Vector3.UP*5)
		mesh.surface_end()
	trail.mesh=mesh
