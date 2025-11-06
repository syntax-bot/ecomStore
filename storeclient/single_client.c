#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <netinet/in.h>

#define SERVER_IP "127.0.0.1" // localhost
#define SERVER_PORT 8080
#define BUFFER_SIZE 4096 // 4KB buffer for response

// --- Helper Functions ---
void error(const char *msg);
int connect_to_server();
void send_request(int sockfd, const char *json_payload);

/**
 * @brief Main function for the interactive client
 */
int main() {
    int sockfd;
    char input_buffer[BUFFER_SIZE];

    printf("Attempting to connect to server at %s:%d...\n", SERVER_IP, SERVER_PORT);
    sockfd = connect_to_server();
    printf("Connected! Type 'exit' or 'quit' to disconnect.\n");

    // Interactive REPL (Read-Eval-Print Loop)
    while (1) {
        printf("\nEnter JSON > ");
        
        // Read a line from the user
        if (fgets(input_buffer, sizeof(input_buffer), stdin) == NULL) {
            break; // EOF (e.g., Ctrl+D)
        }

        // Remove trailing newline character from fgets
        input_buffer[strcspn(input_buffer, "\n")] = 0;

        // Check for exit condition
        if (strcmp(input_buffer, "exit") == 0 || strcmp(input_buffer, "quit") == 0) {
            printf("Disconnecting...\n");
            break;
        }

        if (strlen(input_buffer) == 0) {
            continue; // Skip empty input
        }

        // Send the user's JSON and wait for a response
        send_request(sockfd, input_buffer);
    }

    close(sockfd);
    return 0;
}

/**
 * @brief Prints an error message and exits
 */
void error(const char *msg) {
    perror(msg);
    exit(1);
}

/**
 * @brief Connects to the server and returns the socket file descriptor
 */
int connect_to_server() {
    int sockfd;
    struct sockaddr_in serv_addr;

    // Create socket
    sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0)
        error("ERROR opening socket");

    // Set server address details
    bzero((char *)&serv_addr, sizeof(serv_addr));
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port = htons(SERVER_PORT);
    if (inet_pton(AF_INET, SERVER_IP, &serv_addr.sin_addr) <= 0)
        error("ERROR invalid server IP");

    // Connect to server
    if (connect(sockfd, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0)
        error("ERROR connecting");

    return sockfd;
}

/**
 * @brief Sends a JSON payload and prints the server's response
 */
void send_request(int sockfd, const char *json_payload) {
    uint32_t payload_len = strlen(json_payload);
    uint32_t net_payload_len = htonl(payload_len); // Convert to network byte order
    char response_buffer[BUFFER_SIZE] = {0};
    uint32_t net_response_len;
    uint32_t response_len;

    printf("----------------------------------------\n");
    printf("Sending Request:\n%s\n\n", json_payload);

    // 1. Send the 4-byte length prefix
    if (write(sockfd, &net_payload_len, sizeof(uint32_t)) < 0) {
        perror("ERROR writing length to socket");
        return;
    }

    // 2. Send the JSON payload
    if (write(sockfd, json_payload, payload_len) < 0) {
        perror("ERROR writing payload to socket");
        return;
    }

    // 3. Read the 4-byte response length
    if (read(sockfd, &net_response_len, sizeof(uint32_t)) <= 0) {
        perror("ERROR reading response length or server disconnected");
        return;
    }
    response_len = ntohl(net_response_len);

    if (response_len > sizeof(response_buffer) - 1) {
        fprintf(stderr, "ERROR: Response length (%u) exceeds buffer size.\n", response_len);
        // We can't read this response, so we'll just return and let the user try again
        return;
    }

    // 4. Read the JSON response payload
    int total_bytes_read = 0;
    while (total_bytes_read < response_len) {
        int bytes_read = read(sockfd, response_buffer + total_bytes_read, response_len - total_bytes_read);
        if (bytes_read <= 0) {
            perror("ERROR reading response payload or server disconnected");
            return;
        }
        total_bytes_read += bytes_read;
    }

    // Null-terminate the buffer
    response_buffer[total_bytes_read] = '\0';

    printf("Server Response:\n%s\n", response_buffer);
    printf("----------------------------------------");
}

