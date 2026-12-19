#pragma once

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/classes/image.hpp>

namespace godot
{
  class ShapeData : public RefCounted
  {
    GDCLASS(ShapeData, RefCounted)

  private:
    int number;
    Vector2 corner;
    PackedVector2Array path;
    Color color;
    String color_string;
    Ref<Image> image;

  protected:
    static void _bind_methods();

  public:
    ShapeData();
    ~ShapeData();
    int get_number();
    Vector2 get_corner();
    PackedVector2Array get_path();
    Color get_color();
    String get_color_string();
    Ref<Image> get_image();
    Dictionary to_json_dict();

    friend class BoardshapesData;
  };

  class BoardshapesData : public RefCounted
  {
    GDCLASS(BoardshapesData, RefCounted)

  private:
    String version;
    String error_message;
    TypedArray<ShapeData> shapes;

  protected:
    static void _bind_methods();

  public:
    BoardshapesData();
    ~BoardshapesData();
    String get_version();
    String get_error_message();
    TypedArray<ShapeData> get_shapes();
    Error load_from_binary(const PackedByteArray &data);
    Error load_from_json(const String &json);
    Error load_from_dict(const Dictionary &dict);
    Dictionary to_json_dict();
    PackedByteArray BoardshapesData::save_to_binary();
  };
}