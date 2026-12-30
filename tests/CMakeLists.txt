cmake_minimum_required(VERSION 3.17)
project(pico_midi_adapter_tests C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
enable_testing()

add_executable(test_midi_profiles
    test_midi_profiles.c
    ../midi_profiles.c
)
target_include_directories(test_midi_profiles PRIVATE ..)
add_test(NAME midi_profiles COMMAND test_midi_profiles)

add_executable(test_midi_packet_queue
    test_midi_packet_queue.c
    ../midi_packet_queue.c
)
target_include_directories(test_midi_packet_queue PRIVATE ..)
add_test(NAME midi_packet_queue COMMAND test_midi_packet_queue)

add_executable(test_midi_host_descriptor
    test_midi_host_descriptor.c
    ../midi_host_descriptor.c
    ../midi_profiles.c
)
target_include_directories(test_midi_host_descriptor PRIVATE ..)
add_test(NAME midi_host_descriptor COMMAND test_midi_host_descriptor)

add_executable(test_midi_recovery
    test_midi_recovery.c
    ../midi_recovery.c
)
target_include_directories(test_midi_recovery PRIVATE ..)
add_test(NAME midi_recovery COMMAND test_midi_recovery)
