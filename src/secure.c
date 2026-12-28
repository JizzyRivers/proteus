/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0 */

#include "secure.h"
#include "bearssl/inc/bearssl.h"
#ifdef TEST_ROOTS
#include TEST_ROOTS
#else
#include "roots.h"
#endif
#include <stdlib.h>
#include <string.h>

struct secure
{
	br_ssl_client_context client;
	br_x509_minimal_context check;
	uint32_t day, second;
	unsigned char buffer[BR_SSL_BUFSIZE_BIDI];
};

/* The clock of an xbox is often years behind (an empty clock battery), so a
certificate from after now is fine. One that is over is not, and it is never
earlier than the day roots.h was made */
static int in_time(void *with, uint32_t from_day, uint32_t from_second, uint32_t to_day, uint32_t to_second)
{
	const secure *line = with;

	(void)from_day;
	(void)from_second;
	return line->day > to_day || (line->day == to_day && line->second > to_second);
}

/* BearSSL asks the system for luck here, but it got its own already */
br_prng_seeder br_prng_seeder_system(const char **name)
{
	if (name)
		*name = "none";
	return 0;
}

secure *secure_start(const char *host, const unsigned char luck[32], unsigned long long now)
{
	static const uint16_t suites[] = {
		BR_TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256,
		BR_TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256,
		BR_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,
		BR_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,
		BR_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384,
		BR_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384
	};
	static const br_hash_class *const hashes[] = { &br_sha256_vtable, &br_sha384_vtable, &br_sha512_vtable };
	secure *line = malloc(sizeof(*line));
	br_ssl_engine_context *engine;
	int i;

	if (!line)
		return 0;
	memset(line, 0, sizeof(*line));
	line->day = (uint32_t)(now / 86400) + 719528;
	line->second = (uint32_t)(now % 86400);
	if (now / 86400 > 1000000 || line->day < ROOTS_DAY)
	{
		line->day = ROOTS_DAY;
		line->second = 0;
	}

	br_ssl_client_zero(&line->client);
	engine = &line->client.eng;
	br_ssl_engine_set_versions(engine, BR_TLS12, BR_TLS12);
	br_ssl_engine_set_suites(engine, suites, sizeof(suites) / sizeof(*suites));
	br_ssl_engine_set_ec(engine, &br_ec_all_m31);
	br_ssl_engine_set_rsavrfy(engine, br_rsa_i31_pkcs1_vrfy);
	br_ssl_engine_set_ecdsa(engine, br_ecdsa_i31_vrfy_asn1);
	br_ssl_engine_set_prf_sha256(engine, br_tls12_sha256_prf);
	br_ssl_engine_set_prf_sha384(engine, br_tls12_sha384_prf);
	br_ssl_engine_set_chapol(engine, &br_sslrec_in_chapol_vtable, &br_sslrec_out_chapol_vtable);
	br_ssl_engine_set_chacha20(engine, br_chacha20_ct_run);
	br_ssl_engine_set_poly1305(engine, br_poly1305_ctmul_run);
	br_ssl_engine_set_gcm(engine, &br_sslrec_in_gcm_vtable, &br_sslrec_out_gcm_vtable);
	br_ssl_engine_set_aes_ctr(engine, &br_aes_ct_ctr_vtable);
	br_ssl_engine_set_ghash(engine, br_ghash_ctmul);

	br_x509_minimal_init(&line->check, &br_sha256_vtable, ROOTS, sizeof(ROOTS) / sizeof(*ROOTS));
	br_x509_minimal_set_rsa(&line->check, br_rsa_i31_pkcs1_vrfy);
	br_x509_minimal_set_ecdsa(&line->check, &br_ec_all_m31, br_ecdsa_i31_vrfy_asn1);
	br_x509_minimal_set_time_callback(&line->check, line, in_time);
	for (i = 0; i < 3; i++)
	{
		br_ssl_engine_set_hash(engine, br_sha256_ID + i, hashes[i]);
		br_x509_minimal_set_hash(&line->check, br_sha256_ID + i, hashes[i]);
	}
	br_ssl_engine_set_x509(engine, &line->check.vtable);

	br_ssl_engine_set_buffer(engine, line->buffer, sizeof(line->buffer), 1);
	br_ssl_engine_inject_entropy(engine, luck, 32);
	/* (if it does not start it is closed, and secure_over says so) */
	br_ssl_client_reset(&line->client, host, 0);
	return line;
}

void secure_end(secure *line)
{
	free(line);
}

unsigned char *secure_out(secure *line, size_t *size)
{
	return br_ssl_engine_sendrec_buf(&line->client.eng, size);
}

void secure_sent(secure *line, size_t size)
{
	br_ssl_engine_sendrec_ack(&line->client.eng, size);
}

unsigned char *secure_in(secure *line, size_t *size)
{
	return br_ssl_engine_recvrec_buf(&line->client.eng, size);
}

void secure_came(secure *line, size_t size)
{
	br_ssl_engine_recvrec_ack(&line->client.eng, size);
}

unsigned char *secure_room(secure *line, size_t *size)
{
	return br_ssl_engine_sendapp_buf(&line->client.eng, size);
}

void secure_say(secure *line, size_t size)
{
	br_ssl_engine_sendapp_ack(&line->client.eng, size);
	br_ssl_engine_flush(&line->client.eng, 0);
}

unsigned char *secure_heard(secure *line, size_t *size)
{
	return br_ssl_engine_recvapp_buf(&line->client.eng, size);
}

void secure_used(secure *line, size_t size)
{
	br_ssl_engine_recvapp_ack(&line->client.eng, size);
}

int secure_over(secure *line)
{
	if (br_ssl_engine_current_state(&line->client.eng) != BR_SSL_CLOSED)
		return 0;
	return br_ssl_engine_last_error(&line->client.eng) == BR_ERR_OK ? 1 : -1;
}

const char *secure_wrong(secure *line)
{
	switch (br_ssl_engine_last_error(&line->client.eng))
	{
	case BR_ERR_X509_EXPIRED:
		return "its certificate is over. is the clock of ur xbox right?";
	case BR_ERR_X509_BAD_SERVER_NAME:
		return "that site shows a certificate of another site. not trusted";
	case BR_ERR_X509_NOT_TRUSTED:
		return "nobody it knows vouches for that site. get it on a pc";
	}
	return "no safe line to that site. get it on a pc";
}
