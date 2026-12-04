/* The program get_serv.cpp */
/*
 * Checking service  --port entries for a host
 */
#include <stdio.h>
#include <netdb.h>
#include <netinet/in.h>

int main(void) {
	struct servent	*serv;
	static char	protocol[10], service[10];

	printf("Enter service to look up: ");
	if (scanf("%9s", service) != 1) {
		fprintf(stderr, "no service given\n");
		return 1;
	}

	printf("Enter protocol to look up:");
	if (scanf("%9s", protocol) != 1) {
		fprintf(stderr, "no protocol given\n");
		return 1;
	}

	serv = getservbyname(service, protocol);
	if (serv != (struct servent *) NULL) {
		printf("Here is what I found\n");
		printf("Official name \t: %s\n", serv->s_name);
		printf("Aliases\t\t:");
		while (*serv->s_aliases) {
			printf("%s", *serv->s_aliases);
			++serv->s_aliases;
		}
		printf("\nPort number    : %i\n", htons(serv->s_port));
		printf("Protocol Family: %s\n\n", serv->s_proto);
	} else
		printf("Service %s for   protocol %s not found\n",
			service, protocol);

	return 0;
}