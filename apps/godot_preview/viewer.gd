extends Node3D
const Scene = preload("res://scene_data.gd")
const Player=preload("res://kz_player.gd")
const Run=preload("res://kz_run.gd")
const Motion=preload("res://kz_motion.gd")
var player:=Player.new()
var can_simulate:=false
var job_commands: Array=[]
const LIMIT := 1048576
var tcp := StreamPeerTCP.new()
var buffer := PackedByteArray()
var hello_sent := false
var session := ""
var event_seq := 0
var requests := {}
var active := ""
var generation := 0
var scene: Scene
var camera := Camera3D.new()
var focus := Vector3.ZERO
var distance := 200.0
var yaw := 0.72
var pitch := 0.44
var modes := OptionButton.new()
var hull := OptionButton.new()
var model := SpinBox.new()
var height := SpinBox.new()
var collision := CheckButton.new()
var geometry:=OptionButton.new()
var shell_scope:=OptionButton.new()
var shell_request:=""
var wireframe:=CheckButton.new()
var probe_button:=Button.new()
var probe_result:=Label.new()
var shell_view: Node3D
const CollisionView=preload("res://collision_view.gd")
var labels := CheckButton.new()
var note := Label.new()
var title := Label.new()
var details := Label.new()
var root_path := ""
var staged_id := ""
var spawn_index := 0

func _ready() -> void:
	get_window().title="GAMS · BSP 3D Viewer"
	add_child(camera)
	camera.near=0.3
	camera.far=120000
	var panel:=PanelContainer.new()
	add_child(panel)
	panel.position=Vector2(12,12)
	var layout:=VBoxContainer.new()
	panel.add_child(layout)
	layout.add_child(title)
	title.text="Waiting for Qt session"
	var row:=HBoxContainer.new()
	layout.add_child(row)
	for name_text in ["BSP Preview","GoldSrc Texture Preview","Lightmap Preview","Collision Preview"]:
		modes.add_item(name_text)
	row.add_child(modes)
	modes.item_selected.connect(change_mode)
	collision.text="Collision"
	row.add_child(collision)
	collision.toggled.connect(func(_on): update_slice())
	labels.text="Entities"
	labels.button_pressed=true
	row.add_child(labels)
	labels.toggled.connect(func(on): if scene: scene.markers.visible=on)
	var reset:=Button.new()
	reset.text="Frame map"
	row.add_child(reset)
	reset.pressed.connect(frame_map)
	var spawn:=Button.new()
	spawn.text="Go to spawn"
	row.add_child(spawn)
	spawn.pressed.connect(go_to_spawn)
	var controls:=HBoxContainer.new()
	layout.add_child(controls)
	for item in ["3D hull","Z slice"]: geometry.add_item(item)
	controls.add_child(geometry)
	geometry.item_selected.connect(func(_i): update_slice())
	for label in ["Selected model","World + static","All compiled (rest pose)"]: shell_scope.add_item(label)
	controls.add_child(shell_scope)
	shell_scope.item_selected.connect(func(_v): update_slice())
	wireframe.text="Edges"
	wireframe.button_pressed=true
	controls.add_child(wireframe)
	wireframe.toggled.connect(func(_v): update_slice())
	for i in 4: hull.add_item("Hull %d" % i)
	hull.select(1)
	controls.add_child(hull)
	hull.item_selected.connect(func(_i): update_slice())
	for pair in [["Model",model],["GoldSrc Z",height]]:
		var caption:=Label.new()
		caption.text=pair[0]
		controls.add_child(caption)
		controls.add_child(pair[1])
	model.value_changed.connect(func(_i): update_slice())
	height.min_value=-65536
	height.max_value=65536
	height.step=1
	height.value_changed.connect(func(_i): update_slice())
	probe_button.text="Probe view 256u"
	controls.add_child(probe_button)
	probe_button.pressed.connect(probe_view)
	layout.add_child(note)
	layout.add_child(probe_result)
	# Keep the legacy IPC replay state available to archived sessions.
	var replay_controls:=VBoxContainer.new()
	layout.add_child(replay_controls)
	player.controls(replay_controls,camera)
	replay_controls.hide()
	layout.add_child(details)
	details.autowrap_mode=TextServer.AUTOWRAP_WORD_SMART
	details.custom_minimum_size.x=480
	var help:=Label.new()
	help.text="RMB orbit / WASD fly  ·  MMB pan  ·  Wheel zoom  ·  F frame"
	layout.add_child(help)
	root_path=OS.get_environment("GAMS_PREVIEW_ROOT")
	if OS.get_environment("GAMS_PREVIEW_NONCE").is_empty() or !root_path.is_absolute_path():
		title.text="Open this viewer from GAMS → BSP Inspector"
		set_process(false)
		return
	tcp.big_endian=true
	if tcp.connect_to_host("127.0.0.1",int(OS.get_environment("GAMS_PREVIEW_PORT")))!=OK:
		get_tree().quit(2)
	camera_pose()

func send(o: Dictionary) -> void:
	o.protocol_version="1.0"
	o.session_id=session
	var bytes:=JSON.stringify(o).to_utf8_buffer()
	tcp.put_u32(bytes.size())
	tcp.put_data(bytes)

func reply(id: String,kind: String,extra: Dictionary={}) -> void:
	var o: Dictionary=extra.duplicate()
	o.type=kind
	o.request_id=id
	send(o)

func event(id: String,kind: String,snap: String,extra: Dictionary={}) -> void:
	event_seq+=1
	extra=extra.duplicate()
	extra.event=kind
	extra.event_seq=event_seq
	extra.snapshot_id=snap
	reply(id,"event",extra)

func _process(dt: float) -> void:
	if !player.playing and !player.replay and scene and Input.is_mouse_button_pressed(MOUSE_BUTTON_RIGHT):
		var lateral:=int(Input.is_physical_key_pressed(KEY_D))-int(Input.is_physical_key_pressed(KEY_A))
		var forward:=int(Input.is_physical_key_pressed(KEY_W))-int(Input.is_physical_key_pressed(KEY_S))
		var step: Vector3=camera.basis.x*lateral-camera.basis.z*forward
		if !step.is_zero_approx():
			focus+=step.normalized()*dt*maxf(160,distance)
			camera_pose()
	tcp.poll()
	if tcp.get_status()==StreamPeerTCP.STATUS_CONNECTING:
		return
	if tcp.get_status()!=StreamPeerTCP.STATUS_CONNECTED:
		get_tree().quit(2)
		return
	if !hello_sent:
		send({"type":"hello","request_id":"hello","nonce":OS.get_environment("GAMS_PREVIEW_NONCE"),
			"capabilities":["bsp_scene_v1","static_lightmap","hull_slice","hull_shell_v1","kz_motion_v1"],"min_version":"1.0","max_version":"1.0"})
		OS.unset_environment("GAMS_PREVIEW_NONCE")
		hello_sent=true
	var n:=mini(tcp.get_available_bytes(),LIMIT+4-buffer.size())
	if n>0:
		var result:=tcp.get_partial_data(n)
		if result[0]!=OK:
			get_tree().quit(2)
			return
		buffer.append_array(result[1])
	while buffer.size()>=4:
		var size: int=(buffer[0]<<24)|(buffer[1]<<16)|(buffer[2]<<8)|buffer[3]
		if size<1 or size>LIMIT:
			get_tree().quit(2)
			return
		if buffer.size()<size+4: return
		var msg=JSON.parse_string(buffer.slice(4,4+size).get_string_from_utf8())
		buffer=buffer.slice(4+size)
		if typeof(msg)!=TYPE_DICTIONARY or msg.get("protocol_version")!="1.0":
			get_tree().quit(2)
			return
		handle(msg)
	if !job_commands.is_empty(): simulation_batch()

func _physics_process(_dt: float) -> void:
	player.physics()

func _input(e: InputEvent) -> void:
	if player.input(e): get_viewport().set_input_as_handled()

func _notification(what: int) -> void:
	if what==NOTIFICATION_APPLICATION_FOCUS_OUT and player:
		player.stop("Window lost focus")

func handle(msg: Dictionary) -> void:
	if session.is_empty():
		if msg.get("type")!="welcome" or str(msg.get("session_id","")).is_empty() or !"bsp_scene_v1" in msg.get("capabilities",[]):
			get_tree().quit(2)
			return
		session=msg.session_id
		can_simulate="kz_motion_v1" in msg.capabilities
		title.text="Connected · no scene"
		return
	if msg.get("session_id")!=session or msg.get("type")!="request":
		get_tree().quit(2)
		return
	var id:=str(msg.get("request_id",""))
	var method:=str(msg.get("method",""))
	if !(msg.get("params",{}) is Dictionary):
		reply(id,"error",{"code":"INVALID_PARAMS","message":"Expected a parameter object"})
		return
	var p: Dictionary=msg.get("params",{})
	var snap:=str(p.get("snapshot_id",""))
	var signature:=JSON.stringify([method,p]).sha256_text()
	if id.is_empty(): return
	if requests.has(id):
		if requests[id][0]==signature: send(requests[id][1])
		else: reply(id,"error",{"code":"ID_CONFLICT","message":"Request ID reused"})
		return
	var response: Dictionary={"type":"response","request_id":id,"ok":true}
	if method in ["simulate","trajectory_samples","cancel"] and (!scene or snap!=active):
		response.merge({"type":"error","code":"STALE_SNAPSHOT","message":"Snapshot expired"},true)
	elif method in ["simulate","trajectory_samples","cancel"] and !can_simulate:
		response.merge({"type":"error","code":"UNSUPPORTED","message":"KZ capability required"},true)
	elif method=="simulate":
		var problem:=prepare_simulation(p,id)
		if problem!="": response.merge({"type":"error","code":"INVALID_SIMULATION","message":problem},true)
	elif method in ["trajectory_samples","cancel"]:
		if p.get("trajectory_id")!=player.running_id or player.running_id=="" or !player.external:
			response.merge({"type":"error","code":"STALE_TRAJECTORY","message":"Unknown trajectory handle"},true)
		elif method=="trajectory_samples":
			var first:=sample_index(p.get("first"))
			var count:=sample_index(p.get("count"))
			if !job_commands.is_empty() or count<1 or count>128 or first<0 or first>player.external.samples.size()-count:
				response.merge({"type":"error","code":"INVALID_RANGE","message":"Invalid sample range"},true)
			else:
				var rows: Array=[]
				for i in range(first,first+count):
					var s: Array=player.external.samples[i]
					rows.append([i+1,Run.gold(s[0]),Run.gold(s[1]),s[2],s[3],Run.gold(s[4])])
				response.samples=rows
	elif method in ["set_camera","set_mode","show_collision","close_snapshot"] and (snap!=active and !(method=="close_snapshot" and snap==staged_id)):
		response.merge({"type":"error","code":"STALE_SNAPSHOT","message":"Snapshot expired"},true)
	elif method not in ["open_snapshot","close_snapshot","set_mode","set_camera","show_collision","ping","shutdown","simulate","trajectory_samples","cancel"]:
		response.merge({"type":"error","code":"UNSUPPORTED","message":"Unknown preview command"},true)
	elif method in ["show_collision","set_camera","set_mode"] and !scene:
		response.merge({"type":"error","code":"STALE_SNAPSHOT","message":"Scene unavailable"},true)
	elif method=="set_mode" and int(p.get("mode",-1)) not in range(4):
		response.merge({"type":"error","code":"INVALID_MODE","message":"Unknown preview mode"},true)
	requests[id]=[signature,response]
	if requests.size()>256: requests.erase(requests.keys()[0])
	send(response)
	if response.type=="error": return
	match method:
		"cancel":
			clear_job("Cancelled by caller")
		"open_snapshot":
			generation+=1
			staged_id=snap
			load_snapshot.call_deferred(id,p,generation)
		"close_snapshot":
			generation+=1
			staged_id=""
			clear_job("Scene closed")
			player.bind(null,[])
			if scene: scene.queue_free()
			scene=null
			shell_view=null
			active=""
			title.text="Connected · no scene"
			details.text=""
			note.text=""
			probe_result.text=""
		"shutdown":
			get_tree().quit()
		"set_mode":
			modes.select(int(p.mode))
			change_mode(modes.selected)
		"show_collision":
			collision.set_pressed_no_signal(p.get("visible",true))
			geometry.select(0 if p.get("geometry","slice")=="shell" else 1)
			shell_scope.select(clampi(int(p.get("scope",1 if p.get("all_static",false) else 0)),0,2))
			wireframe.set_pressed_no_signal(p.get("edges",true))
			model.set_value_no_signal(clampi(int(p.get("model",model.value)),0,scene.models_count-1))
			hull.select(clampi(int(p.get("hull",hull.selected)),0,3))
			height.set_value_no_signal(p.get("height",height.value))
			update_slice(id)
		"set_camera":
			player.stop()
			focus=Scene.v(p.get("focus",[focus.x,focus.y,focus.z]))
			distance=clampf(p.get("distance",distance),0.75,100000)
			yaw=p.get("yaw",yaw)
			pitch=clampf(p.get("pitch",pitch),-1.54,1.54)
			camera_pose()

func sample_index(value: Variant) -> int:
	if typeof(value) not in [TYPE_FLOAT,TYPE_INT]: return -1
	if !is_finite(value) or value<0 or value>Motion.MAX_TICKS or floor(value)!=value: return -1
	return int(value)

func prepare_simulation(p: Dictionary,id: String) -> String:
	if !job_commands.is_empty(): return "Simulation already running"
	var cmds=p.get("inputs")
	var point=p.get("start")
	var value=p.get("air_acceleration")
	if typeof(value) not in [TYPE_FLOAT,TYPE_INT]: return "Invalid air acceleration"
	var aa:=float(value)
	var cs: bool=p.get("profile_hash")==Motion.profile_hash(aa,true)
	if aa not in [10.0,100.0] or (!cs and p.get("profile_hash")!=Motion.profile_hash(aa)): return "Profile mismatch"
	if !(cmds is Array) or cmds.is_empty() or cmds.size()>Motion.MAX_TICKS: return "Invalid tick count"
	if p.get("first_tick",0)!=0 or p.get("last_tick",cmds.size()-1)!=cmds.size()-1: return "Invalid tick interval"
	if !(point is Array) or point.size()!=3: return "Invalid GoldSrc start"
	for coord in point:
		if typeof(coord) not in [TYPE_FLOAT,TYPE_INT] or !is_finite(coord) or absf(coord)>65536: return "Invalid start coordinate"
	for cmd in cmds:
		if !Run.valid(cmd): return "Invalid input row"
	var record:=Run.new()
	if !record.begin(player.world,Vector3(-point[1],point[2],-point[0]),aa,cs): return record.motion.error
	player.external=record
	player.running_id=id
	job_commands=cmds
	return ""

func clear_job(reason: String) -> void:
	if !job_commands.is_empty():
		event(player.running_id,"trajectory_failed",active,{"code":"CANCELLED","message":reason})
	job_commands=[]
	player.external=null
	player.running_id=""

func simulation_batch() -> void:
	var record:=player.external
	for i in mini(16,job_commands.size()-record.motion.tick):
		if !record.advance(job_commands[record.motion.tick]):
			event(player.running_id,"trajectory_failed",active,{"code":"COLLISION_UNAVAILABLE","message":record.motion.error})
			job_commands=[]
			player.running_id=""
			player.external=null
			return
	if record.motion.tick==job_commands.size():
		job_commands=[]
		var result:=record.summary()
		result.trajectory_id=player.running_id
		if !player.playing and !player.replay: player.draw(record)
		event(player.running_id,"trajectory_ready",active,result)

func fail(id: String,snap: String,code: String,message: String) -> void:
	if staged_id==snap: staged_id=""
	event(id,"scene_failed",snap,{"code":code,"message":message})

func load_snapshot(id: String,p: Dictionary,revision: int) -> void:
	var snap:=str(p.get("snapshot_id",""))
	if revision!=generation:
		event(id,"scene_failed",snap,{"code":"STALE_SNAPSHOT","message":"Superseded load"})
		return
	# Only one generated filename under the inherited session root, no resource URIs or absolute input paths.
	var file_name:=str(p.get("path",""))
	if snap.length()!=36 or !snap.replace("-","").is_valid_hex_number(false) or file_name!=snap+".json" or p.get("format_version")!=1 or p.get("source")!="bsp":
		fail(id,snap,"INVALID_SNAPSHOT","Invalid handle or package version")
		return
	var file:=FileAccess.open(root_path.path_join(file_name),FileAccess.READ)
	if !file or file.get_length()!=int(p.get("size",-1)) or file.get_length()>128*1024*1024:
		fail(id,snap,"INVALID_SNAPSHOT","Snapshot length or handle mismatch")
		return
	var bytes:=file.get_buffer(file.get_length())
	file.close()
	var digest:=HashingContext.new()
	digest.start(HashingContext.HASH_SHA256)
	digest.update(bytes)
	if digest.finish().hex_encode()!=p.get("sha256"):
		fail(id,snap,"HASH_MISMATCH","Scene package fingerprint mismatch")
		return
	var d=JSON.parse_string(bytes.get_string_from_utf8())
	if typeof(d)!=TYPE_DICTIONARY or d.get("source_sha256")!=p.get("source_sha256"):
		fail(id,snap,"INVALID_SNAPSHOT","BSP fingerprint or scene data mismatch")
		return
	var candidate:=Scene.new()
	if !candidate.load_scene(d):
		candidate.free()
		fail(id,snap,"INVALID_SNAPSHOT","Invalid decoded scene")
		return
	clear_job("Snapshot replaced")
	if scene: scene.queue_free()
	scene=candidate
	add_child(scene)
	shell_view=CollisionView.new()
	scene.add_child(shell_view)
	shell_view.configure(scene,d.entities)
	shell_view.completed.connect(func(result: Dictionary):
		if scene==candidate and !shell_request.is_empty():
			var request_id:=shell_request
			shell_request=""
			event(request_id,"collision_ready" if result.error=="" else "collision_failed",active,result))
	shell_view.changed.connect(func(message: String):
		if scene==candidate and collision.button_pressed and geometry.selected==0: note.text=message)
	player.bind(scene,d.entities)
	active=snap
	staged_id=""
	model.max_value=scene.models_count-1
	model.value=0
	height.value=scene.center.y
	scene.markers.visible=labels.button_pressed
	change_mode(modes.selected)
	frame_map()
	spawn_index=0
	if !scene.spawn_positions.is_empty(): go_to_spawn()
	title.text="BSP · "+str(p.source_sha256).left(16)+" · %d faces" % scene.face_count
	if p.has("build_id"): title.text+=" · build "+str(p.build_id)
	title.tooltip_text=str(p.source_sha256)
	details.text="\n".join(scene.omissions)
	event(id,"scene_ready",snap,{"faces":scene.face_count,"models":scene.models_count,"entities":d.entities.size(),
		"source_sha256":d.source_sha256,"textures":d.textures.size(),"surfaces":scene.materials.size(),
		"kz_profiles":[Motion.profile_hash(10),Motion.profile_hash(100)],
		"cs_reference_profiles":[Motion.profile_hash(10,true),Motion.profile_hash(100,true)],
		"atlases":d.atlases.size(),"omissions":scene.omissions})

func go_to_spawn() -> void:
	if !scene or scene.spawn_positions.is_empty(): return
	var eye:=scene.spawn_positions[spawn_index]+Vector3.UP*16
	player.spawn=spawn_index
	spawn_index=(spawn_index+1)%scene.spawn_positions.size()
	distance=24
	pitch=0
	yaw=0
	focus=eye-Vector3.BACK*distance
	camera_pose()

func frame_map() -> void:
	if scene:
		focus=scene.center
		distance=scene.radius*2.6
		camera_pose()

func camera_pose() -> void:
	camera.position=focus+distance*Vector3(sin(yaw)*cos(pitch),sin(pitch),cos(yaw)*cos(pitch))
	camera.look_at(focus)

func change_mode(value: int) -> void:
	if !scene: return
	scene.mode(value)
	if value==3: collision.button_pressed=true
	update_slice()

static func goldsrc(v: Vector3) -> Vector3:
	return Vector3(-v.z,-v.x,v.y)

func probe_view() -> void:
	if !scene: return
	var start:=camera.global_position
	var end:=start-camera.global_basis.z*256
	var r: Dictionary=shell_view.probe(start,end,int(model.value),hull.selected,shell_scope.selected)
	if r.error!="": probe_result.text=r.error;return
	var state: String="start solid" if r.solid else ("hit model %d" % r.model if r.hit else "clear")
	probe_result.text="%s → %s  ·  %s at %s  ·  %.3f u  ·  normal %s" % [
		goldsrc(start).snappedf(0.01),goldsrc(end).snappedf(0.01),state,goldsrc(r.point).snappedf(0.01),r.distance,goldsrc(r.normal).snappedf(0.001)]

func update_slice(request_id: String="") -> void:
	shell_request=request_id
	probe_result.text=""
	if !scene: return
	var shell: bool=geometry.selected==0
	height.editable=!shell
	shell_scope.disabled=!shell
	wireframe.disabled=!shell
	probe_button.disabled=!shell or !collision.button_pressed
	model.editable=!(shell and shell_scope.selected!=0)
	scene.section.visible=collision.button_pressed and !shell
	if collision.button_pressed and shell:
		shell_view.request(int(model.value),hull.selected,shell_scope.selected,wireframe.button_pressed)
	else:
		shell_view.hide_shell()
		note.text=scene.slice(int(model.value),hull.selected,height.value) if collision.button_pressed else ""

func _unhandled_input(e: InputEvent) -> void:
	if e is InputEventMouseMotion:
		if e.button_mask & MOUSE_BUTTON_MASK_RIGHT:
			yaw-=e.relative.x*0.007
			pitch=clampf(pitch+e.relative.y*0.007,-1.54,1.54)
		elif e.button_mask & MOUSE_BUTTON_MASK_MIDDLE:
			focus+=(-camera.transform.basis.x*e.relative.x+camera.transform.basis.y*e.relative.y)*distance*0.0015
		camera_pose()
	elif e is InputEventMouseButton and e.pressed:
		if e.button_index==MOUSE_BUTTON_WHEEL_UP: distance=maxf(0.75,distance/1.18)
		if e.button_index==MOUSE_BUTTON_WHEEL_DOWN: distance=minf(100000,distance*1.18)
		camera_pose()
	elif e is InputEventKey and e.pressed and e.keycode==KEY_F:
		frame_map()
