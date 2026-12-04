/* The program socketpair.cpp */
/* Creates a socket pair, forks a child process and uses the created
 * process to communicate information between the parent and child.
 */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#define BUF_SZ 10

int main(void) {
	int	sock[2];
	int	cpid, i;
	static char buf[BUF_SZ];

	if (socketpair(PF_UNIX, SOCK_STREAM, 0, sock) < 0) {
		perror("Generation error");
		exit(1);
	}

	switch (cpid = (int) fork()) {
	    case -1:
		perror("Bad fork");
		exit(2);
	    case  0:		/* The child process */
		close(sock[1]);
		for (i = 0; i < 10; i += 2) {
			sleep(1);
			sprintf(buf, "c:%d\n", i);
			if (write(sock[0], buf, sizeof(buf)) < 0) {
				perror("child write");
				exit(3);
			}
			if (read(sock[0], buf, BUF_SZ) < 0) {
				perror("child read");
				exit(3);
			}
			printf("c->%s", buf); /* Message from the parent */
		}
		close(sock[0]);
		break;
	    default:			/* The parent process */
		close(sock[0]);
		for (i = 1; i < 10; i += 2) {
			sleep(1);
			if (read(sock[1], buf, BUF_SZ) < 0) {
				perror("parent read");
				exit(3);
			}
			printf("p->%s", buf); /* Message from child */
			sprintf(buf, "p: %d\n", i);
			if (write(sock[1], buf, sizeof(buf)) < 0) {
				perror("parent write");
				exit(3);
			}
		}
		close(sock[1]);
	}
	return 0;
}