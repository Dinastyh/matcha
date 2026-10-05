tests_sources = files('spm.c')

matcha_tests = executable(
  'matcha-tests',
  tests_sources,
  dependencies: [matcha_dep, criterion],
  include_directories: matcha_internal_incs,
)

test('Unitary Tests', matcha_tests)
