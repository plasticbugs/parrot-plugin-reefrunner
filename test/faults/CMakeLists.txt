# test/faults: a plugin for test/run.sh, sim/test.sh and the console test
# plan (main.c says what it does). It builds for the cart too, from a
# CMakeLists.txt that adds this folder.
add_executable(faulttest main.c)
parrotcart_screen(faulttest FAULTS)
cvcart_plugin(faulttest ID parrotcart.faulttest NAME "Fault Test" VERSION 1.0.0 BY "Parrot Cart"
              FILE FAULTEST.CVP)
