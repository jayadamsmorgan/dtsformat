project(
  'dtsformat',
  'c',
  version: '0.1.0',
  default_options: [
    'c_std=c11',
    'warning_level=3',
    'werror=true',
  ],
)

src = files(
  'src/buffer.c',
  'src/config.c',
  'src/formatter.c',
  'src/main.c',
)

inc = include_directories('src')

dtsformat_exe = executable(
  'dtsformat',
  src,
  include_directories: inc,
  install: true,
)

subdir('tests')
