/* The program server_game.cpp */

/* Server for the guess_word game (iterative schema) */

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <ctype.h>
#include <syslog.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netdb.h>
#include <errno.h>

int maxlives = 12;

#define MAXLEN	80		/* max size of string */
#define SERVER_GAME_TCP_PORT	1066


void guess_word(int, int);

int main(void)
{
int	sock, fd, client_len, opt;
struct	sockaddr_in server, client;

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
	perror("accepting connection"); 
	exit(3);
		}

	printf("guess_word start\n");
	fflush(stdout);
		
	guess_word(fd, fd);
	close(fd);
	   }
}

/*--------------------------- guess_word() function --------------------------*/

void guess_word(int in, int out)
{
	
	char word_[MAXLEN] = "green";	/* The hidden word, the '\0' matters */
	char *whole_word, part_word[MAXLEN], guess[MAXLEN], outbuf[MAXLEN * 2];
	int lives = maxlives;	/* Number of lives left */
	int game_state = 'I';	/* I => Incomplete, W => User Won, L => User Lost */
	int i, good_guess, word_length, nread;
	char letter;
	char hostname[MAXLEN];
	
	if (gethostname(hostname, sizeof(hostname)) < 0)
		strcpy(hostname, "unknown");
	hostname[sizeof(hostname) - 1] = '\0';

	snprintf(outbuf, sizeof(outbuf), "Playing on host: %s:\n\n", hostname);
	if (write(out, outbuf, strlen(outbuf)) < 0)
		return;

			/* Pick a word */
		
	whole_word = word_;
	word_length = strlen(whole_word);
  	syslog(LOG_USER|LOG_INFO, "server_game chose word %s", whole_word);
	
		/* No letters are guessed initially */
	for (i=0; i < word_length; i++)
		part_word[i] = '-';
	part_word[word_length] = '\0';
	
	snprintf(outbuf, sizeof(outbuf), " %s   %d\n", part_word, lives);
	if (write(out, outbuf, strlen(outbuf)) < 0)
		return;

	while (game_state == 'I')
		/* Get guess letters from User */
 {   nread = read(in, guess, sizeof(guess) - 1);
	if (nread <= 0)
		return;	/* The client has closed the connection */
	guess[nread] = '\0';

		/* telnet sends the letter together with CR LF: use the
		   first visible character of the received line */
	for (i = 0; i < nread; i++)
		if (!isspace((unsigned char) guess[i]))
			break;
	if (i == nread)
		continue;	/* An empty line is not a guess */

	letter = (char) tolower((unsigned char) guess[i]);
	good_guess = 0;
	for (i=0; i < word_length; i++)
	    { if (letter == whole_word[i])
		{ good_guess = 1;
		  part_word[i] = whole_word[i];
		}
	    }
	  if (! good_guess) lives--;
	  if (strcmp(whole_word, part_word) == 0)
		game_state = 'W';	/* W => User Won  */
	     else if (lives == 0)
	    { game_state = 'L';	/* L => User Lost */ 
	      strcpy(part_word, whole_word);  /* Show User the word */		 		
	    }
	  snprintf (outbuf, sizeof(outbuf), " %s   %d\n", part_word, lives);
	  if (write(out, outbuf, strlen(outbuf)) < 0)
	  	return;
	}

	if (game_state == 'W')
		snprintf(outbuf, sizeof(outbuf), "You won! The word is %s\n", whole_word);
	else
		snprintf(outbuf, sizeof(outbuf), "You lost. The word is %s\n", whole_word);
	if (write(out, outbuf, strlen(outbuf)) < 0)
		return;
}

/*----------------------- end of guess_word() function -------------------------*/