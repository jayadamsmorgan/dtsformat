python = import('python').find_installation('python3')

test(
  'formatter-fixtures',
  python,
  args: [
    files('test_formatter.py'),
    dtsformat_exe,
    meson.current_source_dir(),
  ],
)
