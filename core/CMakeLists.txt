cmake_minimum_required(VERSION 3.20)
project(gesture_core C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_library(gesture_core STATIC
    src/frame_protocol.c
    src/gesture.c
    src/hand.c
    src/dino.c
    src/name_entry.c
    src/scoreboard.c
    src/snake.c
)
target_include_directories(gesture_core PUBLIC include)
target_link_libraries(gesture_core PUBLIC m)
target_compile_options(gesture_core PRIVATE -Wall -Wextra -Werror)

enable_testing()
add_executable(test_core tests/test_core.c)
target_link_libraries(test_core PRIVATE gesture_core)
if(NOT WIN32)
    target_compile_options(test_core PRIVATE -Wall -Wextra -Werror -g -fsanitize=address,undefined)
    target_link_options(test_core PRIVATE -fsanitize=address,undefined)
else()
    target_compile_options(test_core PRIVATE -Wall -Wextra -Werror -g)
endif()
add_test(NAME test_core COMMAND test_core)
