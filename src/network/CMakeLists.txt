add_library(network STATIC
  context.cpp
  session.cpp
)

target_include_directories(network
  PUBLIC
    ${PROJECT_SOURCE_DIR}/include
    ${chess-library_SOURCE_DIR}/include
)

target_link_libraries(network
  PUBLIC
    Boost::boost
    frozen::frozen
    nlohmann_json::nlohmann_json
    spdlog::spdlog
)
