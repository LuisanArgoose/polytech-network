/* The program server_game_multi.cpp */

/* Server for the guess_word game (concurrent schema: one process per connection) */

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <ctype.h>
#include <syslog.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <netdb.h>
#include <errno.h>

int maxlives = 12;

#define MAXLEN	80		/* max size of string */
#define SERVER_GAME_TCP_PORT	1066


void guess_word(int, int);
static void reap_children(int);

int main(void)
{
int	sock, fd, client_len, opt;
pid_t	pid;
struct	sockaddr_in server, client;
struct	sigaction sa;

/* Finished children must not stay in the process table as zombies, and
   accept() must not fail with EINTR when a child exits */
memset(&sa, 0, sizeof(sa));
sa.sa_handler = reap_children;
sa.sa_flags   = SA_RESTART;
sigaction(SIGCHLD, &sa, NULL);

sock = socket(AF_INET, SOCK_STREAM, 0);
  if (sock < 0)	{
	perror("creating stream socket");
	exit(1);
		}

/* The port stays bound for a while after the server is killed, so the
   restart would fail without this option */
opt = 1;
setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

server.sin_family	= AF_INET;
server.sin_addr.s_addr	= htonl(INADDR_ANY);
server.sin_port		= htons(SERVER_GAME_TCP_PORT);

if (bind(sock, (struct sockaddr *) &server, sizeof (server)) < 0) {
	perror("binding socket");
	exit(2);
	}

listen(sock, 5);
printf("start to listen\n");
fflush(stdout);

while (1)  {
client_len = sizeof(client);
  if ((fd = accept(sock, (struct sockaddr *) &client, (socklen_t *)&client_len)) < 0)  {
	if (errno == EINTR)
		continue;
	perror("accepting connection");
	exit(3);
		}

	if ((pid = fork()) < 0)	{
		perror("forking child");
		close(fd);	/* The parent keeps serving other clients */
		continue;
		}

	if (pid == 0)	{
		/* Child-process the request */
		close(sock);	/* The listening socket is not used by the child */
		printf("child %d: guess_word start\n", (int) getpid());
		fflush(stdout);
		guess_word(fd, fd);
		close(fd);
		exit(0);	/* Child is done */
		}

	/* Parent does not use the connection: it belongs to the child now */
	close(fd);
   }
}

/*--------------------------- reap_children() function -----------------------*/

static void reap_children(int signo)
{
	(void) signo;
	while (waitpid(-1, NULL, WNOHANG) > 0)
		;	/* Collect every finished child */
}

/*--------------------------- guess_word() function --------------------------*/

void guess_word(int in, int out)
{
	char word_[MAXLEN] = "green";	/* The hidden word, '\0' is significant */
	char part_word[MAXLEN], guess[MAXLEN], outbuf[MAXLEN * 2];
	char hostname[MAXLEN];
	char letter;
	int lives = maxlives;	/* Number of lives left */
	int game_state = 'I';	/* I => Incomplete, W => User Won, L => User Lost */
	int i, good_guess, word_length, nread;

	if (gethostname(hostname, sizeof(hostname)) < 0)
		strcpy(hostname, "unknown");
	hostname[sizeof(hostname) - 1] = '\0';

	snprintf(outbuf, sizeof(outbuf), "Playing on host: %s:\n\n", hostname);
	if (write(out, outbuf, strlen(outbuf)) < 0)
		return;

	word_length = strlen(word_);
	syslog(LOG_USER|LOG_INFO, "server_game_multi chose word %s", word_);

		/* No letters are guessed initially */
	for (i = 0; i < word_length; i++)
		part_word[i] = '-';
	part_word[word_length] = '\0';

	snprintf(outbuf, sizeof(outbuf), " %s   %d\n", part_word, lives);
	if (write(out, outbuf, strlen(outbuf)) < 0)
		return;

	while (game_state == 'I')
		/* Get guess letters from User */
	{
	  nread = read(in, guess, sizeof(guess) - 1);
	  if (nread <= 0)
		return;		/* The client has closed the connection */
	  guess[nread] = '\0';

	  /* telnet sends the letter together with CR LF: take the first
	     visible character of the received line */
	  for (i = 0; i < nread; i++)
		if (!isspace((unsigned char) guess[i]))
			break;
	  if (i == nread)
		continue;	/* An empty line is not a guess */

	  letter = (char) tolower((unsigned char) guess[i]);
	  good_guess = 0;
	  for (i = 0; i < word_length; i++)
	    { if (letter == word_[i])
		{ good_guess = 1;
		  part_word[i] = word_[i];
		}
	    }
	  if (! good_guess) lives--;
	  if (strcmp(word_, part_word) == 0)
		game_state = 'W';	/* W => User Won  */
	     else if (lives == 0)
	    { game_state = 'L';	/* L => User Lost */
	      strcpy(part_word, word_);  /* Show User the word */
	    }
	  snprintf(outbuf, sizeof(outbuf), " %s   %d\n", part_word, lives);
	  if (write(out, outbuf, strlen(outbuf)) < 0)
	  	return;
	}

	if (game_state == 'W')
		snprintf(outbuf, sizeof(outbuf), "You won! The word is %s\n", word_);
	else
		snprintf(outbuf, sizeof(outbuf), "You lost. The word is %s\n", word_);
	if (write(out, outbuf, strlen(outbuf)) < 0)
		return;
}

/*----------------------- end of guess_word() function -------------------------*/