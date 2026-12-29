// SPDX-License-Identifier: Apache-2.0
#include "signaling.h"
#include "private.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "http/parser.h"
#include "lwip/netdb.h"
#include "lwip/sockets.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/net_sockets.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "task.h"

extern const unsigned char live_bouffalo_ca[], live_bouffalo_ca_end[];

typedef struct {
  mbedtls_net_context net;
  mbedtls_ssl_context ssl;
  mbedtls_ssl_config config;
  mbedtls_entropy_context entropy;
  mbedtls_ctr_drbg_context random;
  mbedtls_x509_crt roots;
  TickType_t start;
  bool (*cancelled)(void);
} tls_t;

typedef struct {
  char *buffer;
  size_t capacity;
  size_t length;
  bool complete;
} body_t;

static int load_roots(mbedtls_x509_crt *roots) {
  const unsigned char *cursor = live_bouffalo_ca;
  size_t remaining = (uintptr_t)live_bouffalo_ca_end - (uintptr_t)cursor;
  if (remaining < 2) {
    return -1;
  }
  while (remaining >= 2) {
    size_t length = ((size_t)cursor[0] << 8) | cursor[1];
    cursor += 2;
    remaining -= 2;
    if (!length || length > remaining) {
      return -1;
    }
    int result = mbedtls_x509_crt_parse_der_nocopy(roots, cursor, length);
    if (result != 0) {
      return result;
    }
    cursor += length;
    remaining -= length;
  }
  return remaining ? -1 : 0;
}

static bool waiting(const tls_t *tls) {
  return !tls->cancelled() &&
         xTaskGetTickCount() - tls->start < pdMS_TO_TICKS(20000);
}

static int connect_socket(tls_t *tls) {
  const struct addrinfo hints = {.ai_family = AF_INET,
                                 .ai_socktype = SOCK_STREAM};
  struct addrinfo *addresses = NULL;
  if (getaddrinfo(LIVE_BOUFFALO_SIGNAL_HOST, LIVE_BOUFFALO_SIGNAL_PORT, &hints,
                  &addresses) != 0) {
    printf("Live HTTPS: DNS lookup failed\r\n");
    return -1;
  }
  int result = -1;
  for (struct addrinfo *address = addresses; address && waiting(tls);
       address = address->ai_next) {
    tls->net.fd =
        socket(address->ai_family, address->ai_socktype, address->ai_protocol);
    if (tls->net.fd < 0)
      continue;
    if (mbedtls_net_set_nonblock(&tls->net) == 0) {
      result = connect(tls->net.fd, address->ai_addr, address->ai_addrlen);
      if (result < 0 && errno == EINPROGRESS) {
        while (waiting(tls)) {
          fd_set writes;
          FD_ZERO(&writes);
          FD_SET(tls->net.fd, &writes);
          struct timeval timeout = {.tv_usec = 100000};
          int ready = select(tls->net.fd + 1, NULL, &writes, NULL, &timeout);
          if (ready == 0)
            continue;
          int error = 0;
          socklen_t length = sizeof(error);
          if (ready > 0 &&
              getsockopt(tls->net.fd, SOL_SOCKET, SO_ERROR, &error, &length) ==
                  0 &&
              error == 0) {
            result = 0;
          }
          break;
        }
      }
      if (result == 0)
        break;
    }
    mbedtls_net_free(&tls->net);
  }
  freeaddrinfo(addresses);
  return result;
}

static bool retry(int code) {
  return code == MBEDTLS_ERR_SSL_WANT_READ ||
         code == MBEDTLS_ERR_SSL_WANT_WRITE;
}

static int write_all(tls_t *tls, const char *data, size_t length) {
  while (length && waiting(tls)) {
    int count =
        mbedtls_ssl_write(&tls->ssl, (const unsigned char *)data, length);
    if (count > 0) {
      data += count;
      length -= count;
    } else if (retry(count)) {
      vTaskDelay(1);
    } else {
      return -1;
    }
  }
  return length ? -1 : 0;
}

static int append_body(struct http_parser *parser, const char *data,
                       size_t length) {
  body_t *body = parser->data;
  if (length > body->capacity - body->length)
    return 1;
  memcpy(body->buffer + body->length, data, length);
  body->length += length;
  return 0;
}

static int complete_body(struct http_parser *parser) {
  body_t *body = parser->data;
  body->complete = true;
  http_parser_pause(parser, 1);
  return 0;
}

static int read_response(tls_t *tls, char *buffer, size_t capacity,
                         size_t *length) {
  body_t body = {.buffer = buffer, .capacity = capacity - 1};
  struct http_parser parser = {.data = &body};
  http_parser_init(&parser, HTTP_RESPONSE);
  const struct http_parser_settings settings = {
      .on_body = append_body,
      .on_message_complete = complete_body,
  };
  char chunk[1024];
  while (waiting(tls)) {
    int count =
        mbedtls_ssl_read(&tls->ssl, (unsigned char *)chunk, sizeof(chunk));
    if (retry(count)) {
      vTaskDelay(1);
      continue;
    }
    if (count == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY)
      count = 0;
    if (count < 0)
      break;
    size_t consumed = http_parser_execute(&parser, &settings, chunk, count);
    if (body.complete) {
      buffer[body.length] = '\0';
      *length = body.length;
      return parser.status_code;
    }
    if (!count || consumed != (size_t)count ||
        HTTP_PARSER_ERRNO(&parser) != HPE_OK)
      break;
  }
  return -1;
}

int live_https_signal(const char *key, const char *offer, char *answer,
                      size_t capacity, size_t *length,
                      bool (*cancelled)(void)) {
  size_t offer_length = strlen(offer);
  char header[160];
  int size = snprintf(header, sizeof(header),
                      "\r\nContent-Type: application/json\r\nContent-Length: "
                      "%zu\r\nConnection: close\r\n\r\n",
                      offer_length);
  if (size <= 0 || (size_t)size >= sizeof(header) || !capacity)
    return -1;
  const char preamble[] =
      "POST /v1/live/sessions HTTP/1.1\r\n"
      "Host: " LIVE_BOUFFALO_SIGNAL_HOST ":" LIVE_BOUFFALO_SIGNAL_PORT "\r\n"
      "Authorization: Bearer ";
  tls_t tls = {.start = xTaskGetTickCount(), .cancelled = cancelled};
  mbedtls_net_init(&tls.net);
  mbedtls_ssl_init(&tls.ssl);
  mbedtls_ssl_config_init(&tls.config);
  mbedtls_entropy_init(&tls.entropy);
  mbedtls_ctr_drbg_init(&tls.random);
  mbedtls_x509_crt_init(&tls.roots);
  int status = -1;

  int result = load_roots(&tls.roots);
  if (result == 0)
    result = mbedtls_ctr_drbg_seed(&tls.random, mbedtls_entropy_func,
                                   &tls.entropy, NULL, 0);
  if (result == 0)
    result = mbedtls_ssl_config_defaults(&tls.config, MBEDTLS_SSL_IS_CLIENT,
                                          MBEDTLS_SSL_TRANSPORT_STREAM,
                                          MBEDTLS_SSL_PRESET_DEFAULT);
  if (result != 0) {
    printf("Live HTTPS: TLS initialization failed (%d)\r\n", result);
    goto done;
  }
  mbedtls_ssl_conf_authmode(&tls.config, MBEDTLS_SSL_VERIFY_REQUIRED);
  mbedtls_ssl_conf_ca_chain(&tls.config, &tls.roots, NULL);
  mbedtls_ssl_conf_rng(&tls.config, mbedtls_ctr_drbg_random, &tls.random);
  if (mbedtls_ssl_setup(&tls.ssl, &tls.config) != 0 ||
      mbedtls_ssl_set_hostname(&tls.ssl, LIVE_BOUFFALO_SIGNAL_HOST) != 0 ||
      connect_socket(&tls) != 0) {
    printf("Live HTTPS: connection failed\r\n");
    goto done;
  }
  mbedtls_ssl_set_bio(&tls.ssl, &tls.net, mbedtls_net_send, mbedtls_net_recv,
                      NULL);
  while ((result = mbedtls_ssl_handshake(&tls.ssl)) != 0) {
    if (!retry(result) || !waiting(&tls)) {
      printf("Live HTTPS: TLS handshake failed (%d, verify=0x%lx)\r\n", result,
             (unsigned long)mbedtls_ssl_get_verify_result(&tls.ssl));
      goto done;
    }
    vTaskDelay(1);
  }
  if (write_all(&tls, preamble, sizeof(preamble) - 1) != 0 ||
      write_all(&tls, key, strlen(key)) != 0 ||
      write_all(&tls, header, size) != 0 ||
      write_all(&tls, offer, offer_length) != 0) {
    printf("Live HTTPS: request write failed\r\n");
    goto done;
  }
  status = read_response(&tls, answer, capacity, length);
done:
  mbedtls_ssl_free(&tls.ssl);
  mbedtls_net_free(&tls.net);
  mbedtls_ssl_config_free(&tls.config);
  mbedtls_x509_crt_free(&tls.roots);
  mbedtls_ctr_drbg_free(&tls.random);
  mbedtls_entropy_free(&tls.entropy);
  return status;
}
