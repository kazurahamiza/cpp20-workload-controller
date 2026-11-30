# CMake generated Testfile for 
# Source directory: C:/my kiro app
# Build directory: C:/my kiro app/build
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test("unit" "C:/my kiro app/build/test_engine.exe")
set_tests_properties("unit" PROPERTIES  _BACKTRACE_TRIPLES "C:/my kiro app/CMakeLists.txt;43;add_test;C:/my kiro app/CMakeLists.txt;0;")
add_test("stress" "C:/my kiro app/build/test_breaker.exe")
set_tests_properties("stress" PROPERTIES  _BACKTRACE_TRIPLES "C:/my kiro app/CMakeLists.txt;44;add_test;C:/my kiro app/CMakeLists.txt;0;")
add_test("unit_ubsan" "C:/my kiro app/build/test_engine_ubsan.exe")
set_tests_properties("unit_ubsan" PROPERTIES  _BACKTRACE_TRIPLES "C:/my kiro app/CMakeLists.txt;79;add_test;C:/my kiro app/CMakeLists.txt;0;")
add_test("stress_ubsan" "C:/my kiro app/build/test_breaker_ubsan.exe")
set_tests_properties("stress_ubsan" PROPERTIES  _BACKTRACE_TRIPLES "C:/my kiro app/CMakeLists.txt;80;add_test;C:/my kiro app/CMakeLists.txt;0;")
add_test("unit_asan" "C:/my kiro app/build/test_engine_asan.exe")
set_tests_properties("unit_asan" PROPERTIES  _BACKTRACE_TRIPLES "C:/my kiro app/CMakeLists.txt;114;add_test;C:/my kiro app/CMakeLists.txt;0;")
add_test("stress_asan" "C:/my kiro app/build/test_breaker_asan.exe")
set_tests_properties("stress_asan" PROPERTIES  _BACKTRACE_TRIPLES "C:/my kiro app/CMakeLists.txt;115;add_test;C:/my kiro app/CMakeLists.txt;0;")
