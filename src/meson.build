# Include dirs needed to build the library itself
utils_inc = include_directories('utils')
spm_inc = include_directories('spm')

matcha_internal_incs = [pub_inc, utils_inc, spm_inc]

matcha_config_args = []
if not get_option('param_checks')
  matcha_config_args += ['-DMATCHA_NO_PARAM_CHECKS']
endif

dispatch = get_option('dispatch')
matcha_config_args += ['-DMATCHA_DISPATCH_' + dispatch.to_upper()]

if dispatch == 'ifunc'
  if cc.get_id() not in ['gcc', 'clang']
    error('dispatch=ifunc requires a GNU-compatible compiler')
  endif
  if host_machine.system() not in ['linux', 'freebsd']
    error('dispatch=ifunc requires an ELF target supporting GNU indirect' +
          ' functions')
  endif
  if host_machine.cpu_family() not in ['x86', 'x86_64', 'aarch64']
    error('dispatch=ifunc has no resolver for @0@'.format(
      host_machine.cpu_family()))
  endif
endif

dispatch_isa = get_option('dispatch_isa')
if dispatch == 'static'
  if host_machine.cpu_family() in ['x86', 'x86_64']
    static_isas = ['base', 'sse2', 'avx2', 'avx512f']
  elif host_machine.cpu_family() == 'aarch64'
    static_isas = ['base', 'neon']
  else
    static_isas = ['base']
  endif
  if dispatch_isa not in static_isas
    error('dispatch_isa=@0@ is not available for @1@, valid choices: @2@'.format(
      dispatch_isa, host_machine.cpu_family(), ', '.join(static_isas)))
  endif
  matcha_config_args += [
    '-DMATCHA_DISPATCH_ISA=MATCHA_ISA_' + dispatch_isa.to_upper(),
  ]
elif dispatch_isa != 'base'
  error('dispatch_isa only applies to dispatch=static')
endif

subdir('utils')
subdir('spm')

matcha_sources = [
  files('version.c'),
  utils_sources,
  spm_sources,
]
