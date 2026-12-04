/* The header file local_c_i.h */

#ifndef LOCAL_C_I_H
#define LOCAL_C_I_H

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <ctype.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netdb.h>

#define PORT 6996
static char buf[BUFSIZ]; /* Buffer for messages */

#endif /* LOCAL_C_I_H */