# Unit tests for the shared sieve implementation (no third-party framework).
add_executable(test_prime_sieve test_prime_sieve.cpp)
target_compile_features(test_prime_sieve PRIVATE cxx_std_20)
find_package(Threads REQUIRED)
target_link_libraries(test_prime_sieve PRIVATE Threads::Threads)
add_test(NAME prime_sieve_unit COMMAND test_prime_sieve)

# Integration test: all implementations must agree on the prime count.
# prime_bench locates executables via ./build/release/, so run from the source root.
add_test(NAME prime_bench_integration COMMAND prime_bench -t 4 -n 10000 -c 4)
set_tests_properties(prime_bench_integration PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    TIMEOUT 300)
