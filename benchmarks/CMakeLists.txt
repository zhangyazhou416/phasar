# Benchmarks — run separately (not part of `all`)
add_custom_target(benchmarks
    COMMENT "Run benchmarks via: ctest -R benchmark"
)
