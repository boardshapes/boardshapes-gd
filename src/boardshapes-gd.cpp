#include "boardshapes-gd.h"
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/templates/hash_map.hpp>
#include <godot_cpp/templates/local_vector.hpp>
#include <godot_cpp/classes/bit_map.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/marshalls.hpp>

using namespace godot;

#define GET_BIG_ENDIAN_UINT32(arr, i) (arr[i] << 24) | (arr[i + 1] << 16) | (arr[i + 2] << 8) | arr[i + 3]
#define GET_BIG_ENDIAN_UINT16(arr, i) (arr[i] << 8) | arr[i + 1]

#define FAIL_PARSE(message) \
  error_message = message;  \
  return ERR_PARSE_ERROR;

#define FAIL_PARSE_COND(cond, message) \
  if (cond)                            \
  {                                    \
    error_message = message;           \
    return ERR_PARSE_ERROR;            \
  }

#define FAIL_PARSE_INDEX(index, size, message) \
  if ((index) < 0 || (index) >= (size))        \
  {                                            \
    error_message = message;                   \
    return ERR_PARSE_ERROR;                    \
  }

const int CHUNK_VERSION = 0;
const int CHUNK_COLOR_TABLE = 2;
const int CHUNK_SHAPE_GEOMETRY = 8;
const int CHUNK_SHAPE_COLOR = 9;
const int CHUNK_SHAPE_IMAGE = 10;
const int CHUNK_SHAPE_MASK = 11;

void BoardshapesData::_bind_methods()
{
  ClassDB::bind_method(D_METHOD("get_version"), &BoardshapesData::get_version);
  ClassDB::bind_method(D_METHOD("get_error_message"), &BoardshapesData::get_error_message);
  ClassDB::bind_method(D_METHOD("get_shapes"), &BoardshapesData::get_shapes);
  ClassDB::bind_method(D_METHOD("load_from_binary", "data"), &BoardshapesData::load_from_binary);
  ClassDB::bind_method(D_METHOD("load_from_json", "json"), &BoardshapesData::load_from_json);
  ClassDB::bind_method(D_METHOD("load_from_dict", "dict"), &BoardshapesData::load_from_dict);
  ClassDB::bind_method(D_METHOD("to_json_dict"), &BoardshapesData::to_json_dict);
  ClassDB::bind_method(D_METHOD("save_to_binary"), &BoardshapesData::save_to_binary);

  ADD_PROPERTY(PropertyInfo(Variant::STRING, "version"), "", "get_version");
  ADD_PROPERTY(PropertyInfo(Variant::STRING, "error_message"), "", "get_error_message");
  ADD_PROPERTY(
      PropertyInfo(
          Variant::ARRAY,
          "shapes"),
      "",
      "get_shapes");
}

String BoardshapesData::get_version()
{
  return version;
}

String BoardshapesData::get_error_message()
{
  return error_message;
}

TypedArray<ShapeData> BoardshapesData::get_shapes()
{
  return shapes;
}

Error BoardshapesData::load_from_binary(const PackedByteArray &data)
{
  int64_t size = data.size();
  FAIL_PARSE_COND(size == 0, "Data array provided is empty.");

  // https://docs.godotengine.org/en/stable/tutorials/scripting/cpp/core_types.html#data-access
  const uint8_t *data_ptr = data.ptr();

  FAIL_PARSE_COND(data_ptr[0] != CHUNK_VERSION, "Boardshapes data without an initial VERSION chunk is unsupported.");

  int64_t pos = 0;
  HashMap<Color, String> colorTable{};
  HashMap<uint32_t, Ref<ShapeData>> shapesMap{};
  HashMap<uint32_t, Ref<BitMap>> shapeMasks{};

  while (pos < size)
  {
    uint8_t chunkNumber = data_ptr[pos++];

    switch (chunkNumber)
    {
    case CHUNK_VERSION:
    {
      int64_t stringEnd = data.find(0, pos);

      FAIL_PARSE_COND(stringEnd == -1, "Version string is not null-terminated.");
      FAIL_PARSE_COND(stringEnd < pos || stringEnd >= size, "An unknown error occurred while parsing version data.");

      version = data.slice(pos, stringEnd).get_string_from_utf8();

      pos = stringEnd + 1;
    }
    break;
    case CHUNK_COLOR_TABLE:
    {
      FAIL_PARSE_INDEX(pos + 3, size, "Color table chunk not large enough.");
      uint32_t nColors = GET_BIG_ENDIAN_UINT32(data, pos);

      pos += 4;
      for (size_t i = 0; i < nColors; i++)
      {
        FAIL_PARSE_INDEX(pos + 4, size, "Color table chunk not large enough.");
        Color color{data_ptr[pos] / 255.0f, data_ptr[pos + 1] / 255.0f, data_ptr[pos + 2] / 255.0f, data_ptr[pos + 3] / 255.0f};

        pos += 4;
        int64_t stringEnd = data.find(0, pos);
        FAIL_PARSE_COND(stringEnd == -1, "Color name string is not null-terminated.");
        FAIL_PARSE_COND(stringEnd < pos || stringEnd >= size, "An unknown error occurred while parsing color names.");

        String colorName = data.slice(pos, stringEnd).get_string_from_utf8();
        colorTable.insert(color, colorName);
        pos = stringEnd + 1;
      }
    }
    break;
    case CHUNK_SHAPE_GEOMETRY:
    case CHUNK_SHAPE_COLOR:
    case CHUNK_SHAPE_IMAGE:
    case CHUNK_SHAPE_MASK:
    {
      FAIL_PARSE_INDEX(pos + 4, size, "Shape chunk not large enough.");

      uint32_t shapeNumber = GET_BIG_ENDIAN_UINT32(data, pos);

      Ref<ShapeData> shape;
      if (shapesMap.has(shapeNumber))
      {
        shape = shapesMap[shapeNumber];
      }
      else
      {
        shape = Ref<ShapeData>(memnew(ShapeData));
        shape->number = shapeNumber;
        shapesMap.insert(shapeNumber, shape);
      }

      pos += 4;

      switch (chunkNumber)
      {
      case CHUNK_SHAPE_GEOMETRY:
      {
        FAIL_PARSE_INDEX(pos + 7, size, "Shape geometry chunk not large enough.");

        uint16_t cornerX = GET_BIG_ENDIAN_UINT16(data, pos);
        uint16_t cornerY = GET_BIG_ENDIAN_UINT16(data, pos + 2);
        uint32_t nVertices = GET_BIG_ENDIAN_UINT32(data, pos + 4);

        shape->corner = Vector2(cornerX, cornerY);

        pos += 8;
        FAIL_PARSE_INDEX((pos - 1) + 4 * nVertices, size, "Shape geometry chunk not large enough for all shapes.");

        PackedVector2Array path{};
        path.resize(nVertices);
        for (size_t i = 0; i < nVertices; i++)
        {
          path[i].x = GET_BIG_ENDIAN_UINT16(data, pos);
          path[i].y = GET_BIG_ENDIAN_UINT16(data, pos + 2);
          pos += 4;
        }
        shape->path = path;
      }
      break;
      case CHUNK_SHAPE_COLOR:
      {
        FAIL_PARSE_INDEX(pos + 3, size, "Shape color chunk not large enough.");
        Color color{data_ptr[pos] / 255.0f, data_ptr[pos + 1] / 255.0f, data_ptr[pos + 2] / 255.0f, data_ptr[pos + 3] / 255.0f};
        shape->color = color;
        pos += 4;
      }
      break;
      case CHUNK_SHAPE_IMAGE:
      {
        FAIL_PARSE_INDEX(pos + 3, size, "Shape image chunk not large enough.");

        uint32_t nBytes = GET_BIG_ENDIAN_UINT32(data, pos);
        pos += 4;

        if (nBytes > 0)
        {
          FAIL_PARSE_INDEX((pos - 1) + nBytes, size, "Shape image chunk not large enough.");

          Ref<Image> image = memnew(Image);

          image->load_png_from_buffer(data.slice(pos, pos + nBytes));

          shape->image = image;

          pos += nBytes;
        }
      }
      break;
      case CHUNK_SHAPE_MASK:
      {
        FAIL_PARSE_INDEX(pos + 2, size, "Shape mask chunk not large enough.");
        uint16_t maskWidth = GET_BIG_ENDIAN_UINT16(data, pos);
        FAIL_PARSE_COND(maskWidth == 0, "Shape mask width is 0 which is not valid.");

        bool filled = data_ptr[pos + 2] != 0;
        pos += 3;

        int64_t chunkEnd = data.find(0, pos);
        FAIL_PARSE_COND(chunkEnd == -1, "Shape mask chunk is not null-terminated.");
        FAIL_PARSE_COND(chunkEnd < pos || chunkEnd >= size, "An unknown error occurred while parsing shape masks.");

        if (chunkEnd > pos)
        {
          LocalVector<size_t> runLengths{};
          runLengths.reserve(chunkEnd - pos);

          for (; pos < chunkEnd; pos++)
          {
            uint8_t b1 = data_ptr[pos];

            if ((b1 & 0b10000000) == 0)
            {
              runLengths.push_back(b1 & 0b01111111);
              continue;
            }

            pos++;
            FAIL_PARSE_INDEX(pos, chunkEnd, "Shape mask chunk does not contain valid var-ints.");

            uint8_t b2 = data_ptr[pos];
            if ((b2 & 0b10000000) == 0)
            {
              runLengths.push_back(((b2 & 0b01111111) << 7) | b1 & 0b01111111);
              continue;
            }

            pos++;
            FAIL_PARSE_INDEX(pos, chunkEnd, "Shape mask chunk does not contain valid var-ints.");

            uint8_t b3 = data_ptr[pos];
            if ((b3 & 0b10000000) == 0)
            {
              runLengths.push_back(((b3 & 0b01111111) << 14) | ((b2 & 0b01111111) << 7) | b1 & 0b01111111);
              continue;
            }

            pos++;
            FAIL_PARSE_INDEX(pos, chunkEnd, "Shape mask chunk does not contain valid var-ints.");

            uint8_t b4 = data_ptr[pos];
            runLengths.push_back(((b4 & 0b01111111) << 21) | ((b3 & 0b01111111) << 14) | ((b2 & 0b01111111) << 7) | b1 & 0b01111111);
            FAIL_PARSE_COND((b4 & 0b10000000) != 0, "Shape mask chunk contains a var-int that is too large.");
          }
          pos++;

          size_t sum{0};
          for (auto &&runLength : runLengths)
          {
            sum += runLength;
          }

          FAIL_PARSE_COND(sum % maskWidth != 0, "Shape mask width does not divide evenly into total number of pixels in mask.");
          size_t maskHeight = sum / maskWidth;

          size_t x{0}, y{0};
          Ref<BitMap> maskBmp = memnew(BitMap);
          maskBmp->create(Vector2i{static_cast<int32_t>(maskWidth), static_cast<int32_t>(maskHeight)});
          for (auto &&runLength : runLengths)
          {
            size_t nx = x + runLength;
            if (nx >= maskWidth)
            {
              // fill to end of row
              if (filled)
              {
                maskBmp->set_bit_rect(Rect2i{static_cast<int32_t>(x), static_cast<int32_t>(y), static_cast<int32_t>(maskWidth - x), 1}, true);
              }

              y++;
              nx -= maskWidth;
              size_t h = nx / maskWidth;
              // fill fully filled rows
              if (filled && h > 0)
              {
                maskBmp->set_bit_rect(Rect2i{0, static_cast<int32_t>(y), static_cast<int32_t>(maskWidth), static_cast<int32_t>(h)}, true);
              }

              y += h;
              x = nx % maskWidth;

              // fill part of last row if necessary
              if (filled && x > 0)
              {
                maskBmp->set_bit_rect(Rect2i{0, static_cast<int32_t>(y), static_cast<int32_t>(x), 1}, true);
              }
            }
            else
            {
              if (filled)
              {
                maskBmp->set_bit_rect(Rect2i{static_cast<int32_t>(x), static_cast<int32_t>(y), static_cast<int32_t>(nx - x), 1}, true);
              }

              x = nx;
            }

            filled = !filled;
          }

          shapeMasks[shapeNumber] = maskBmp;
        }
      }
      break;
      default:
        FAIL_PARSE(vformat("Unknown chunk type %d", chunkNumber));
        break;
      }
    }
    break;
    default:
      FAIL_PARSE(vformat("Unknown chunk type %d", chunkNumber));
      break;
    }
  }

  // create images from masks
  for (auto &&kv : shapeMasks)
  {
    auto mask = kv.value;
    auto shape = shapesMap[kv.key];
    Color color = shape->color;

    Vector2i size = mask->get_size();
    Ref<Image> image = Image::create(size.x, size.y, false, Image::FORMAT_RGBA8);

    for (size_t i = 0; i < size.x; i++)
    {
      for (size_t j = 0; j < size.y; j++)
      {
        image->set_pixel(i, j, mask->get_bit(i, j) ? color : Color(0.0f, 0.0f, 0.0f, 0.0f));
      }
    }

    shape->image = image;
  }

  // add color name strings
  for (auto &&kv : shapesMap)
  {
    auto shape = kv.value;
    if (colorTable.has(shape->color))
    {
      shape->color_string = colorTable[shape->color];
    }
  }

  shapes = TypedArray<ShapeData>{};
  shapes.resize(shapesMap.size());

  auto iMap = shapesMap.begin();
  size_t mapSize = shapesMap.size();
  for (size_t i = 0; i < mapSize; i++, ++iMap)
  {
    shapes[i] = iMap->value;
  }

  error_message = String{};
  return OK;
}

PackedByteArray BoardshapesData::save_to_binary()
{
  PackedByteArray data{};

  auto versionBuffer = version.to_utf8_buffer();
  HashMap<uint32_t, PackedByteArray> shapeMaskData{};
  HashMap<String, Color> colorTable{};

  // figure out space to allocate
  {
    size_t n = 0;

    // version chunk: chunk id (1) + version string (version utf8 size) + null byte (1)
    // = 2 static bytes + version utf8 size
    n += 2 + versionBuffer.size();

    for (size_t i = 0; i < shapes.size(); i++)
    {
      Ref<ShapeData> shape = shapes[i];

      // you will use masks and you will like it
      Ref<Image> image = shape->image;
      bool prevFilled = image->get_pixel(0, 0).a > 0.0;
      PackedByteArray maskData = prevFilled ? PackedByteArray{1} : PackedByteArray{0};

      size_t runLength = 0;
      int32_t w = image->get_width();
      int32_t h = image->get_height();

      for (size_t y = 0; y < h; y++)
      {
        for (size_t x = 0; x < w; x++)
        {
          bool filled = image->get_pixel(x, y).a > 0.0;

          if (prevFilled == filled)
          {
            runLength++;
          }
          else
          {
            ERR_FAIL_COND_MSG(runLength < 1, "runLength should always be nonzero here");
            ERR_FAIL_COND_MSG(runLength > 0xFFFFFFFF, "runLength should never be longer than 32 bits, what are you doing?");

            for (; runLength > 0b01111111; runLength >>= 7)
            {
              maskData.append(0b10000000 | runLength);
            }
            maskData.append(runLength);

            runLength = 1;
            prevFilled = filled;
          }
        }
      }

      shapeMaskData[shape->number] = maskData;

      // add the total byte size that this shape will require
      //
      // geometry chunk:
      // chunk id (1) + shape number (4) + corner position (4)
      // + number of vertices (4) + vertices (number of vertices * 4)
      // = 13 static bytes + number of vertices * 4
      //
      // color chunk:
      // chunk id (1) + shape number (4) + 32-bit RGBA color (4)
      // = 9 static bytes
      //
      // mask chunk:
      // chunk id (1) + shape number (4) + mask width (2)
      // + starts filled byte (1 but included with mask data) + mask data (idk) + null byte (1)
      // = 8 static bytes
      //
      // total: 30 static bytes + number of vertices * 4 + mask data length
      n += 30 + (shape->path.size() << 2) + maskData.size();

      // todo: color table thingy
    }
  }

  // version chunk

  return data;
}

Error BoardshapesData::load_from_json(const String &json)
{
  Ref<JSON> parser = memnew(JSON);

  Error err = parser->parse(json);
  if (err != OK)
  {
    error_message = parser->get_error_message();
    return err;
  }

  Variant data = parser->get_data();

  if (data.get_type() != Variant::DICTIONARY)
  {
    error_message = "Data was not a JSON object.";
    return ERR_PARSE_ERROR;
  }

  return load_from_dict(data);
}

Error BoardshapesData::load_from_dict(const Dictionary &dict)
{
  Variant versionVariant = dict.get("version", nullptr);
  if (versionVariant.get_type() != Variant::STRING)
  {
    error_message = "version was not a string.";
    return ERR_PARSE_ERROR;
  }

  version = versionVariant;

  shapes = TypedArray<ShapeData>{};

  Variant shapeDictsVariant = dict.get("shapes", nullptr);
  if (shapeDictsVariant.get_type() != Variant::ARRAY)
  {
    error_message = "shapes was not an array.";
    return ERR_PARSE_ERROR;
  }

  Array shapeDicts = shapeDictsVariant;
  shapes.resize(shapeDicts.size());

  for (size_t i = 0; i < shapeDicts.size(); i++)
  {
    Variant shapeDictVariant = shapeDicts[i];
    if (shapeDictVariant.get_type() != Variant::DICTIONARY)
    {
      error_message = vformat("shapes[%d] is not an object.", i);
      return ERR_PARSE_ERROR;
    }

    Dictionary shapeDict = shapeDictVariant;

    Variant numberVariant = shapeDict.get("number", nullptr);
    if (numberVariant.get_type() != Variant::FLOAT)
    {
      error_message = vformat("shapes[%d] does not have a valid number.", i);
      return ERR_PARSE_ERROR;
    }

    Variant cornerXVariant = shapeDict.get("cornerX", nullptr);
    Variant cornerYVariant = shapeDict.get("cornerY", nullptr);
    if (cornerXVariant.get_type() != Variant::FLOAT || cornerYVariant.get_type() != Variant::FLOAT)
    {
      error_message = vformat("shapes[%d] does not have a valid corner.", i);
      return ERR_PARSE_ERROR;
    }

    Variant pathVariant = shapeDict.get("path", nullptr);
    if (pathVariant.get_type() != Variant::ARRAY)
    {
      error_message = vformat("shapes[%d] does not have an array for a path.", i);
      return ERR_PARSE_ERROR;
    }

    Array path = pathVariant;
    if (path.size() % 2 != 0)
    {
      error_message = vformat("shapes[%d] has a path with an uneven length.", i);
      return ERR_PARSE_ERROR;
    }

    Ref<ShapeData> shape = memnew(ShapeData);
    PackedVector2Array &vectorPath = shape->path;

    vectorPath.resize(path.size() >> 1);
    for (size_t j = 0; j < path.size(); j += 2)
    {
      Variant xVariant = path[j];
      Variant yVariant = path[j + 1];
      if (xVariant.get_type() != Variant::FLOAT || yVariant.get_type() != Variant::FLOAT)
      {
        error_message = vformat("shapes[%d] does not have a valid point at path[%d].", i, j);
        return ERR_PARSE_ERROR;
      }

      vectorPath[j >> 1] = Vector2(xVariant, yVariant);
    }

    Variant colorDictVariant = shapeDict.get("color", nullptr);
    if (colorDictVariant.get_type() != Variant::DICTIONARY)
    {
      error_message = vformat("shapes[%d] does not have a valid color.", i);
      return ERR_PARSE_ERROR;
    }

    Dictionary colorDict = colorDictVariant;
    Variant colorRVariant = colorDict.get("R", nullptr);
    Variant colorGVariant = colorDict.get("G", nullptr);
    Variant colorBVariant = colorDict.get("B", nullptr);
    Variant colorAVariant = colorDict.get("A", nullptr);
    if (
        colorRVariant.get_type() != Variant::FLOAT && colorGVariant.get_type() != Variant::FLOAT && colorBVariant.get_type() != Variant::FLOAT && colorAVariant.get_type() != Variant::FLOAT)
    {
      error_message = vformat("shapes[%d] does not have valid RGBA components for color.", i);
      return ERR_PARSE_ERROR;
    }

    Variant colorStringVariant = shapeDict.get("colorString", nullptr);
    if (colorStringVariant.get_type() != Variant::STRING)
    {
      error_message = vformat("shapes[%d] does not have a color string.", i);
      return ERR_PARSE_ERROR;
    }

    Variant imageBase64Variant = shapeDict.get("image", nullptr);
    if (imageBase64Variant.get_type() != Variant::STRING)
    {
      error_message = vformat("shapes[%d] does not have a base64 image string.", i);
      return ERR_PARSE_ERROR;
    }

    auto imageBytes = Marshalls::get_singleton()->base64_to_raw(imageBase64Variant);

    shape->image = Ref<Image>(memnew(Image));
    Ref<Image> &image = shape->image;

    Error err = image->load_png_from_buffer(imageBytes);
    if (err != OK)
    {
      error_message = vformat("shapes[%d] does not have a valid image.", i);
      return err;
    }

    shape->number = numberVariant;
    shape->corner = Vector2(cornerXVariant, cornerYVariant);
    shape->color = Color(static_cast<float>(colorRVariant) / 255.0, static_cast<float>(colorGVariant) / 255.0, static_cast<float>(colorBVariant) / 255.0, static_cast<float>(colorAVariant) / 255.0);
    shape->color_string = colorStringVariant;

    shapes[i] = shape;
  }

  error_message = String{};
  return OK;
}

Dictionary BoardshapesData::to_json_dict()
{
  Array shapeDicts{};
  shapeDicts.resize(shapes.size());
  for (size_t i = 0; i < shapes.size(); i++)
  {
    Ref<ShapeData> shape = shapes[i];
    shapeDicts[i] = shape->to_json_dict();
  }

  Dictionary dict{};
  dict["version"] = version;
  dict["shapes"] = shapeDicts;

  return dict;
}

BoardshapesData::BoardshapesData()
{
}

BoardshapesData::~BoardshapesData()
{
}

void godot::ShapeData::_bind_methods()
{
  ClassDB::bind_method(D_METHOD("get_number"), &ShapeData::get_number);
  ClassDB::bind_method(D_METHOD("get_corner"), &ShapeData::get_corner);
  ClassDB::bind_method(D_METHOD("get_path"), &ShapeData::get_path);
  ClassDB::bind_method(D_METHOD("get_color"), &ShapeData::get_color);
  ClassDB::bind_method(D_METHOD("get_color_string"), &ShapeData::get_color_string);
  ClassDB::bind_method(D_METHOD("get_image"), &ShapeData::get_image);
  ClassDB::bind_method(D_METHOD("to_json_dict"), &ShapeData::to_json_dict);

  ADD_PROPERTY(PropertyInfo(Variant::INT, "number"), "", "get_number");
  ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "corner"), "", "get_corner");
  ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR2_ARRAY, "path"), "", "get_path");
  ADD_PROPERTY(PropertyInfo(Variant::COLOR, "color"), "", "get_color");
  ADD_PROPERTY(PropertyInfo(Variant::STRING, "color_string"), "", "get_color_string");
  ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "image"), "", "get_image");
}

ShapeData::ShapeData()
{
}

ShapeData::~ShapeData()
{
}

int ShapeData::get_number()
{
  return number;
}

Vector2 ShapeData::get_corner()
{
  return corner;
}

PackedVector2Array ShapeData::get_path()
{
  return path;
}

Color ShapeData::get_color()
{
  return color;
}

String ShapeData::get_color_string()
{
  return color_string;
}

Ref<Image> ShapeData::get_image()
{
  return image;
}

Dictionary ShapeData::to_json_dict()
{
  PackedInt32Array intPath{};
  intPath.resize(path.size() << 1);

  for (size_t i = 0; i < path.size(); i++)
  {
    intPath[i << 1] = static_cast<int32_t>(path[i].x);
    intPath[(i << 1) + 1] = static_cast<int32_t>(path[i].y);
  }

  Dictionary dict{};
  dict["number"] = number;
  dict["cornerX"] = corner.x;
  dict["cornerY"] = corner.y;

  Dictionary colorDict{};
  colorDict["R"] = color.get_r8();
  colorDict["G"] = color.get_g8();
  colorDict["B"] = color.get_b8();
  colorDict["A"] = color.get_a8();

  dict["color"] = colorDict;
  dict["colorString"] = color_string;
  dict["path"] = intPath;
  dict["image"] = Marshalls::get_singleton()->raw_to_base64(image->save_png_to_buffer());

  return dict;
}

#undef GET_BIG_ENDIAN_UINT32
#undef GET_BIG_ENDIAN_UINT16
#undef FAIL_PARSE
#undef FAIL_PARSE_COND
#undef FAIL_PARSE_INDEX