# Features built on the lower layers: the conversation writer, and the specs it reads.
melevel_library(app
  SOURCES
    conversation_check.cc
    conversation_graph.cc
    conversation_probe.cc
    conversation_spec.cc
    conversation_writer.cc
    export_reader.cc
    json.cc
    mod_strings.cc
    voice_camera.cc
    voice_speakers.cc
  DEPS
    ue3
    level
    kismet
)
