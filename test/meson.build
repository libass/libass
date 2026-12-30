if get_option('test').enabled()
    test_src = files('test.c')

    libass_test = executable(
        'libass_test',
        test_src,
        install: false,
        include_directories: incs,
        dependencies: deps + png_deps,
        link_with: libass_for_tools,
    )
endif

libass_memory_limits = executable(
    'memory_limits',
    files('memory_limits.c'),
    install: false,
    include_directories: incs,
    dependencies: deps,
    link_with: libass_for_tools,
    build_by_default: false,
)

test('memory_limits', libass_memory_limits)
