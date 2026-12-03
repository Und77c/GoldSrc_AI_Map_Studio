extends SceneTree
const Hull=preload("res://hull_trace.gd")
const Motion=preload("res://kz_motion.gd")
var failed:=false

func room(which: int) -> Hull:
	var h:=Hull.new()
	h.planes=[Plane(Vector3.UP,36),Plane(Vector3.UP,18),Plane(Vector3.FORWARD,112)]
	h.clips=PackedInt32Array([0,-1,-2,1,-1,-2,2,-2,0,2,-2,1])
	var heads: Array=[0,2 if which==4 else 0,0,3 if which==4 else 1]
	if which==6 or which==7:
		for hull in [1,3]:
			var floor_y:=36 if hull==1 else 18
			var floor_node:=0 if hull==1 else 1
			var extra:=h.planes.size()
			if which==6: h.planes.append(Plane(Vector3.UP,floor_y+16))
			else: h.planes.append(Plane(Vector3(0,1,0.5).normalized(),floor_y/sqrt(1.25)))
			var high:=int(h.clips.size()/3)
			h.clips.append_array(PackedInt32Array([extra,-1,-2]))
			heads[hull]=high+1
			h.planes.append(Plane(Vector3.FORWARD,64 if which==6 else 0))
			h.clips.append_array(PackedInt32Array([extra+1,high,floor_node]))
	h.add_body({"heads":heads,"bounds_a":[-1024,-1024,-1024],
		"bounds_b":[1024,1024,1024]},Vector3.ZERO,0)
	return h

func check_case(rows: Array,cs: bool) -> Dictionary:
	var m:=Motion.new()
	var which:=int(rows[0][0])
	m.reset(room(which),Vector3(0,36.03125,0),float(rows[0][2]),cs)
	if which==9: m.vel=Vector3.FORWARD*500
	var metrics:={"position_max_u":0.0,"position_rms_u":0.0,"velocity_max":0.0,"eye_max_u":0.0,"stamina_max_ms":0.0,"state_mismatches":0}
	for row in rows:
		m.advance(float(row[3]),float(row[4]),deg_to_rad(float(row[5])),row[6]=="1",row[7]=="1")
		var p:=Vector3(-float(row[9]),float(row[10]),-float(row[8]))
		var v:=Vector3(-float(row[12]),float(row[13]),-float(row[11]))
		var delta:=p.distance_to(m.pos)
		metrics.position_max_u=maxf(metrics.position_max_u,delta)
		metrics.position_rms_u+=delta*delta
		metrics.velocity_max=maxf(metrics.velocity_max,v.distance_to(m.vel))
		metrics.eye_max_u=maxf(metrics.eye_max_u,absf(m.eye_height-float(row[17])))
		metrics.stamina_max_ms=maxf(metrics.stamina_max_ms,absf(m.stamina_ms-float(row[16])))
		if m.grounded!=(row[14]=="1") or m.ducked!=(row[15]=="1") or m.error!="": metrics.state_mismatches+=1
	metrics.position_rms_u=sqrt(metrics.position_rms_u/rows.size())
	return metrics

func _initialize() -> void:
	var file:=FileAccess.open(OS.get_cmdline_user_args()[0],FileAccess.READ)
	if !file: quit(1);return
	file.get_csv_line()
	var groups: Array=[[],[],[],[],[],[],[],[],[],[]]
	while file.get_position()<file.get_length():
		var row:=file.get_csv_line()
		if row.size()!=18 or int(row[0]) not in range(groups.size()): quit(1);return
		var group: Array=groups[int(row[0])]
		if int(row[1])!=group.size()+1: quit(1);return
		group.append(row)
	for i in groups.size():
		if groups[i].size()!=190: quit(1);return
		var result:=check_case(groups[i],true)
		print("CALIBRATION ",JSON.stringify({"case":i,"legacy":check_case(groups[i],false),"cs_reference":result}))
		if result.position_max_u>0.03 or result.velocity_max>0.03 or result.eye_max_u>0.005 or result.stamina_max_ms>0.005 or result.state_mismatches!=0: failed=true
	if !failed: print("CALIBRATION_PASSED")
	quit(1 if failed else 0)
