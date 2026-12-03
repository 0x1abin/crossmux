add_executable(WeReadOnDemandTest
  WeReadOnDemandTest.cpp
  ${REPO_ROOT}/lib/WeReadWebApi/src/WeReadOnDemand.cpp
  ${crosspoint_simulator_SOURCE_DIR}/src/HalStorage.cpp
)
target_include_directories(WeReadOnDemandTest BEFORE PRIVATE
  ${crosspoint_simulator_SOURCE_DIR}/src
  ${REPO_ROOT}/lib/WeReadWebApi/src
)
target_compile_definitions(WeReadOnDemandTest PRIVATE CROSSPOINT_EMULATED=1 DESTRUCTOR_CLOSES_FILE=1)
target_link_libraries(WeReadOnDemandTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(WeReadOnDemandTest PROPERTIES RUN_SERIAL TRUE)
