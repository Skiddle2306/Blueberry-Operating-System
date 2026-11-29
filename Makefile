hello: hello.o
	cc hello.o -o hello
hello.o:
	cc -c hello.c -o hello.o
