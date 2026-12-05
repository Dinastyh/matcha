tests_sources = files('spm.c')

if not sanitizers.contains('memory')
  matcha_tests = executable(
    'matcha-tests',
    tests_sources,
    dependencies: [matcha_dep, criterion],
    include_directories: matcha_internal_incs,
    c_args: matcha_config_args + matcha_sanitizer_args,
    link_args: matcha_sanitizer_link_args,
  )
  test('Unitary Tests', matcha_tests)
endif
