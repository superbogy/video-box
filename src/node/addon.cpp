// Node.js N-API binding for the C++ MP4 container core.
// Uses only Node's bundled node_api.h so the addon has no npm dependencies.

#define NAPI_VERSION 8
#include <node_api.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "videobox/box.h"
#include "videobox/cover.h"
#include "videobox/faststart.h"
#include "videobox/media_info.h"
#include "videobox/parser.h"
#include "videobox/probe.h"
#include "videobox/status.h"

namespace {

struct InputView {
  bool is_path = false;
  std::string path;
  const std::uint8_t* data = nullptr;
  std::size_t size = 0;
};

std::string GetString(napi_env env, napi_value value) {
  std::size_t length = 0;
  if (napi_get_value_string_utf8(env, value, nullptr, 0, &length) != napi_ok) {
    return {};
  }
  std::string result(length + 1, '\0');
  std::size_t copied = 0;
  if (napi_get_value_string_utf8(env, value, result.data(), result.size(), &copied) != napi_ok) {
    return {};
  }
  result.resize(copied);
  return result;
}

napi_value MakeString(napi_env env, const std::string& value) {
  napi_value result = nullptr;
  napi_create_string_utf8(env, value.data(), value.size(), &result);
  return result;
}

napi_value MakeNumber(napi_env env, double value) {
  napi_value result = nullptr;
  napi_create_double(env, value, &result);
  return result;
}

void SetProperty(napi_env env, napi_value object, const char* key, napi_value value) {
  napi_set_named_property(env, object, key, value);
}

void SetStringProperty(napi_env env, napi_value object, const char* key,
                       const std::string& value) {
  SetProperty(env, object, key, MakeString(env, value));
}

void SetNumberProperty(napi_env env, napi_value object, const char* key, double value) {
  SetProperty(env, object, key, MakeNumber(env, value));
}

void ThrowStatus(napi_env env, const videobox::Status& status) {
  const std::string code(videobox::ToString(status.code()));
  napi_throw_error(env, code.c_str(), status.message().c_str());
}

bool ReadInput(napi_env env, napi_value value, InputView& out) {
  napi_valuetype type = napi_undefined;
  if (napi_typeof(env, value, &type) != napi_ok) {
    return false;
  }
  if (type == napi_string) {
    out.is_path = true;
    out.path = GetString(env, value);
    return true;
  }
  bool is_buffer = false;
  if (napi_is_buffer(env, value, &is_buffer) == napi_ok && is_buffer) {
    void* data = nullptr;
    std::size_t length = 0;
    if (napi_get_buffer_info(env, value, &data, &length) != napi_ok) {
      return false;
    }
    out.data = static_cast<const std::uint8_t*>(data);
    out.size = length;
    return true;
  }
  napi_throw_type_error(env, "invalid_argument", "input must be a file path string or Buffer");
  return false;
}

std::unique_ptr<videobox::Parser> CreateParser(const InputView& input) {
  if (input.is_path) {
    return std::make_unique<videobox::Parser>(input.path);
  }
  return std::make_unique<videobox::Parser>(input.data, input.size);
}

napi_value VideoStreamToJs(napi_env env, const videobox::VideoStreamInfo& stream) {
  napi_value object = nullptr;
  napi_create_object(env, &object);
  SetStringProperty(env, object, "codec", stream.codec);
  SetNumberProperty(env, object, "width", stream.width);
  SetNumberProperty(env, object, "height", stream.height);
  SetNumberProperty(env, object, "bitrate", static_cast<double>(stream.bitrate));
  SetNumberProperty(env, object, "durationMs", static_cast<double>(stream.duration_ms));

  napi_value frame_rate = nullptr;
  napi_create_object(env, &frame_rate);
  SetNumberProperty(env, frame_rate, "numerator", stream.frame_rate.numerator);
  SetNumberProperty(env, frame_rate, "denominator", stream.frame_rate.denominator);
  SetProperty(env, object, "frameRate", frame_rate);
  return object;
}

napi_value AudioStreamToJs(napi_env env, const videobox::AudioStreamInfo& stream) {
  napi_value object = nullptr;
  napi_create_object(env, &object);
  SetStringProperty(env, object, "codec", stream.codec);
  SetNumberProperty(env, object, "sampleRate", stream.sample_rate);
  SetNumberProperty(env, object, "channels", stream.channels);
  SetNumberProperty(env, object, "bitrate", static_cast<double>(stream.bitrate));
  SetNumberProperty(env, object, "durationMs", static_cast<double>(stream.duration_ms));
  return object;
}

napi_value MediaInfoToJs(napi_env env, const videobox::MediaInfo& info) {
  napi_value object = nullptr;
  napi_create_object(env, &object);
  SetStringProperty(env, object, "container", info.container);
  SetNumberProperty(env, object, "fileSize", static_cast<double>(info.file_size));
  SetNumberProperty(env, object, "durationMs", static_cast<double>(info.duration_ms));
  SetNumberProperty(env, object, "bitrate", static_cast<double>(info.bitrate));

  napi_value moov_before_mdat = nullptr;
  napi_get_boolean(env, info.moov_before_mdat, &moov_before_mdat);
  SetProperty(env, object, "moovBeforeMdat", moov_before_mdat);

  napi_value video_streams = nullptr;
  napi_create_array_with_length(env, info.video_streams.size(), &video_streams);
  for (std::size_t i = 0; i < info.video_streams.size(); ++i) {
    napi_set_element(env, video_streams, static_cast<std::uint32_t>(i),
                     VideoStreamToJs(env, info.video_streams[i]));
  }
  SetProperty(env, object, "videoStreams", video_streams);

  napi_value audio_streams = nullptr;
  napi_create_array_with_length(env, info.audio_streams.size(), &audio_streams);
  for (std::size_t i = 0; i < info.audio_streams.size(); ++i) {
    napi_set_element(env, audio_streams, static_cast<std::uint32_t>(i),
                     AudioStreamToJs(env, info.audio_streams[i]));
  }
  SetProperty(env, object, "audioStreams", audio_streams);

  napi_value tags = nullptr;
  napi_create_object(env, &tags);
  for (const auto& [key, value] : info.tags) {
    napi_set_property(env, tags, MakeString(env, key), MakeString(env, value));
  }
  SetProperty(env, object, "tags", tags);
  return object;
}

napi_value CoverImageToJs(napi_env env, const videobox::CoverImage& cover) {
  napi_value object = nullptr;
  napi_create_object(env, &object);
  SetStringProperty(env, object, "mimeType", cover.mime_type);
  SetNumberProperty(env, object, "width", cover.width);
  SetNumberProperty(env, object, "height", cover.height);

  napi_value buffer = nullptr;
  napi_create_buffer_copy(env, cover.data.size(), cover.data.data(), nullptr, &buffer);
  SetProperty(env, object, "data", buffer);
  return object;
}

napi_value Probe(napi_env env, napi_callback_info info) {
  std::size_t argc = 1;
  napi_value args[1];
  if (napi_get_cb_info(env, info, &argc, args, nullptr, nullptr) != napi_ok) {
    return nullptr;
  }
  if (argc < 1) {
    napi_throw_type_error(env, "invalid_argument", "input is required");
    return nullptr;
  }
  InputView input;
  if (!ReadInput(env, args[0], input)) {
    return nullptr;
  }

  videobox::MediaInfo media;
  const videobox::Status status =
      input.is_path ? videobox::ProbeMedia(std::filesystem::path(input.path), media)
                    : videobox::ProbeMedia(input.data, input.size, media);
  if (!status.ok()) {
    ThrowStatus(env, status);
    return nullptr;
  }
  return MediaInfoToJs(env, media);
}

napi_value Cover(napi_env env, napi_callback_info info) {
  std::size_t argc = 1;
  napi_value args[1];
  if (napi_get_cb_info(env, info, &argc, args, nullptr, nullptr) != napi_ok) {
    return nullptr;
  }
  if (argc < 1) {
    napi_throw_type_error(env, "invalid_argument", "input is required");
    return nullptr;
  }
  InputView input;
  if (!ReadInput(env, args[0], input)) {
    return nullptr;
  }

  videobox::CoverImage cover;
  const videobox::Status status =
      input.is_path ? videobox::ExtractCover(std::filesystem::path(input.path), cover)
                    : videobox::ExtractCover(input.data, input.size, cover);
  if (!status.ok()) {
    if (status.code() == videobox::ErrorCode::kUnsupportedFormat &&
        status.message() == "no embedded cover in file") {
      napi_value null_value = nullptr;
      napi_get_null(env, &null_value);
      return null_value;
    }
    ThrowStatus(env, status);
    return nullptr;
  }
  return CoverImageToJs(env, cover);
}

napi_value IsFaststart(napi_env env, napi_callback_info info) {
  std::size_t argc = 1;
  napi_value args[1];
  if (napi_get_cb_info(env, info, &argc, args, nullptr, nullptr) != napi_ok) {
    return nullptr;
  }
  if (argc < 1) {
    napi_throw_type_error(env, "invalid_argument", "input is required");
    return nullptr;
  }
  InputView input;
  if (!ReadInput(env, args[0], input)) {
    return nullptr;
  }

  auto parser = CreateParser(input);
  videobox::Status status = parser->open();
  if (!status.ok()) {
    ThrowStatus(env, status);
    return nullptr;
  }
  std::vector<videobox::BoxHeader> boxes;
  status = parser->parse_box_headers(boxes);
  if (!status.ok()) {
    ThrowStatus(env, status);
    return nullptr;
  }
  const videobox::BoxHeader* moov = nullptr;
  const videobox::BoxHeader* mdat = nullptr;
  for (const auto& box : boxes) {
    if (box.type == "moov" && moov == nullptr) {
      moov = &box;
    } else if (box.type == "mdat" && mdat == nullptr) {
      mdat = &box;
    }
  }
  if (moov == nullptr || mdat == nullptr) {
    ThrowStatus(env, videobox::Status::Error(videobox::ErrorCode::kUnsupportedFormat,
                                             "unsupported MP4/MOV file (missing moov or mdat)"));
    return nullptr;
  }
  napi_value result = nullptr;
  napi_get_boolean(env, moov->offset < mdat->offset, &result);
  return result;
}

napi_value FaststartBuffer(napi_env env, napi_callback_info info) {
  std::size_t argc = 1;
  napi_value args[1];
  if (napi_get_cb_info(env, info, &argc, args, nullptr, nullptr) != napi_ok) {
    return nullptr;
  }
  if (argc < 1) {
    napi_throw_type_error(env, "invalid_argument", "input is required");
    return nullptr;
  }
  bool is_buffer = false;
  if (napi_is_buffer(env, args[0], &is_buffer) != napi_ok || !is_buffer) {
    napi_throw_type_error(env, "invalid_argument", "input must be a Buffer");
    return nullptr;
  }
  void* data = nullptr;
  std::size_t length = 0;
  if (napi_get_buffer_info(env, args[0], &data, &length) != napi_ok) {
    return nullptr;
  }

  std::vector<std::uint8_t> output;
  const videobox::Status status =
      videobox::ApplyFaststart(static_cast<const std::uint8_t*>(data), length, output);
  if (!status.ok()) {
    ThrowStatus(env, status);
    return nullptr;
  }
  napi_value buffer = nullptr;
  napi_create_buffer_copy(env, output.size(), output.data(), nullptr, &buffer);
  return buffer;
}

napi_value FaststartFile(napi_env env, napi_callback_info info) {
  std::size_t argc = 3;
  napi_value args[3];
  if (napi_get_cb_info(env, info, &argc, args, nullptr, nullptr) != napi_ok) {
    return nullptr;
  }
  if (argc < 2) {
    napi_throw_type_error(env, "invalid_argument", "input and output paths are required");
    return nullptr;
  }
  napi_valuetype input_type = napi_undefined;
  napi_valuetype output_type = napi_undefined;
  napi_typeof(env, args[0], &input_type);
  napi_typeof(env, args[1], &output_type);
  if (input_type != napi_string || output_type != napi_string) {
    napi_throw_type_error(env, "invalid_argument", "input and output must be file paths");
    return nullptr;
  }

  bool overwrite = false;
  if (argc >= 3) {
    napi_valuetype overwrite_type = napi_undefined;
    napi_typeof(env, args[2], &overwrite_type);
    if (overwrite_type == napi_boolean) {
      napi_get_value_bool(env, args[2], &overwrite);
    }
  }

  videobox::FaststartOptions options;
  options.overwrite = overwrite;
  const videobox::Status status =
      videobox::ApplyFaststart(std::filesystem::path(GetString(env, args[0])),
                               std::filesystem::path(GetString(env, args[1])), options);
  if (!status.ok()) {
    ThrowStatus(env, status);
    return nullptr;
  }
  napi_value undefined = nullptr;
  napi_get_undefined(env, &undefined);
  return undefined;
}

}  // namespace

NAPI_MODULE_INIT() {
  napi_property_descriptor properties[] = {
      {"probe", nullptr, Probe, nullptr, nullptr, nullptr, napi_default, nullptr},
      {"cover", nullptr, Cover, nullptr, nullptr, nullptr, napi_default, nullptr},
      {"isFaststart", nullptr, IsFaststart, nullptr, nullptr, nullptr, napi_default, nullptr},
      {"faststartBuffer", nullptr, FaststartBuffer, nullptr, nullptr, nullptr, napi_default,
       nullptr},
      {"faststartFile", nullptr, FaststartFile, nullptr, nullptr, nullptr, napi_default, nullptr},
  };
  napi_define_properties(env, exports, sizeof(properties) / sizeof(properties[0]), properties);
  return exports;
}
