import pathlib,sys
s=pathlib.Path(sys.argv[1]).read_text()
a=s.index('void QwzAirport::frontInput(')
print(s[a:s.index('\n}\n',a)+3])
