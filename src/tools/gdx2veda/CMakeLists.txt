add_executable(gdx2veda
    ${CMAKE_CURRENT_SOURCE_DIR}/vdd.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/gdx2veda.cpp
)

target_link_libraries(gdx2veda PRIVATE
    gdxtools-library
)
