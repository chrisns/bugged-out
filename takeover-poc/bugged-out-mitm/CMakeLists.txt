cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(bugged_out_mitm)

target_sources(app PRIVATE src/main.c)

# Field vs bench build: pass -DDIAG_RANDOM_CLONE=0 (field, clone the target's
# real MAC) or =1 (bench, random-MAC clone). Default in main.c is 1.
if(DEFINED DIAG_RANDOM_CLONE)
  zephyr_compile_definitions(DIAG_RANDOM_CLONE=${DIAG_RANDOM_CLONE})
endif()
