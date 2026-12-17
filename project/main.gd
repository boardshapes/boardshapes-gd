extends Node

var bs: BoardshapesData

func _ready():
	bs = BoardshapesData.new()
	
	var data = FileAccess.get_file_as_bytes("res://output.bshapes")
	var start = Time.get_ticks_msec()
	bs.load_from_binary(data)
	print("Time elapsed: %dms" % (Time.get_ticks_msec() - start))
	print(bs.version)
	print(bs.shapes.size())
	print(bs.shapes.get_typed_class_name())
	
	await get_tree().create_timer(1.0).timeout
	
	bs = BoardshapesData.new()
	var data2 = FileAccess.get_file_as_string("res://output.jshapes")
	var start2 = Time.get_ticks_msec()
	var err = bs.load_from_json(data2)
	if err != OK:
		print("Ooops")
		print(error_string(err))
		print(bs.error_message)
		await get_tree().create_timer(1.0).timeout
		get_tree().quit()
	print("Time elapsed: %dms" % (Time.get_ticks_msec() - start2))
	print(bs.version)
	print(bs.shapes.size())
	print(bs.shapes.get_typed_class_name())
	
	await get_tree().create_timer(1.0).timeout
	
	for shape in bs.shapes:
		print(shape.corner)
	var zipper = ZIPPacker.new()
	zipper.open("res://result.zip", ZIPPacker.APPEND_CREATE)
	for shape in bs.shapes:
		var img = (shape.image as Image)
		zipper.start_file("%d.png" % shape.number)
		zipper.write_file(img.save_png_to_buffer())
		zipper.close_file()
	zipper.close()
	
	await get_tree().create_timer(1.0).timeout
	
	get_tree().quit()
