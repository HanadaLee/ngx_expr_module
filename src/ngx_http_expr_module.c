
/*
 * Copyright (C) Hanada
 */


#include <ngx_config.h>
#include <ngx_core.h>
#include <ngx_http.h>

#include "ngx_http_expr_module.h"


typedef struct ngx_http_expr_def_s  ngx_http_expr_def_t;
typedef struct ngx_http_expr_func_s  ngx_http_expr_func_t;


#if !(NGX_EXT)

typedef struct {
    ngx_http_complex_value_t           value;

    union {
        ngx_msec_t                     msec;
        time_t                         sec;
    } u;
} ngx_http_expr_complex_value_time_t;

#endif


typedef struct {
    unsigned                           has_timestamp:1;
    unsigned                           use_local_time:1;
    ngx_http_complex_value_t           timestamp;
    ngx_expr_range_t                   year;
    ngx_expr_range_t                   month;
    ngx_expr_range_t                   day;
    ngx_expr_range_t                   wday;
    ngx_expr_range_t                   hour;
    ngx_expr_range_t                   min;
    ngx_expr_range_t                   sec;
    ngx_int_t                          gmt_offset;
} ngx_http_expr_time_t;


struct ngx_http_expr_def_s {
    ngx_http_expr_func_t               *func;
    unsigned                            ignore_case:1;
    unsigned                            bool_value:1;
    unsigned                            negative:1;
    union {
        ngx_http_complex_value_t       values[3];

        struct {
            ngx_http_complex_value_t  value;
            ngx_array_t               list_values; /* complex values */
            ngx_expr_set_t           *set;
        } list;

        struct {
            ngx_http_complex_value_t   value;
            ngx_expr_ip_ranges_t      *ranges;
        } ip_range;

#if (NGX_PCRE)
        struct {
            ngx_http_complex_value_t   value;
            ngx_http_regex_t          *regex;
        } regex_match;
#endif

        ngx_array_t                    terms;       /* ngx_expr_term_t */
        ngx_http_expr_time_t          *time;
    } u;
};


typedef struct {
    ngx_expr_id_t                      id;
    ngx_expr_func_e                    type;
    ngx_array_t                        definitions; /* definition pointers */
} ngx_http_expr_scope_entry_t;


typedef struct {
    ngx_array_t       entries;     /* scope entries */
    ngx_expr_index_t  effective;
    ngx_expr_tree_t  *index;
    unsigned          finalized:1;
} ngx_http_expr_loc_conf_t;


typedef struct {
    ngx_expr_registry_t   registry;
    u_char               *cycle_state;
} ngx_http_expr_main_conf_t;


typedef ngx_int_t (*ngx_http_expr_func_pt)(ngx_http_request_t *r,
    ngx_http_expr_def_t *definition, ngx_uint_t depth);


struct ngx_http_expr_func_s {
    ngx_str_t                          name;
    ngx_http_expr_func_pt              handler;
    ngx_expr_func_e                    type;
    ngx_uint_t                         min_args;
    ngx_uint_t                         max_args;
    unsigned                           allow_ignore_case:1;
};


static void *ngx_http_expr_create_main_conf(ngx_conf_t *cf);
static void *ngx_http_expr_create_loc_conf(ngx_conf_t *cf);
static char *ngx_http_expr_merge_loc_conf(ngx_conf_t *cf,
    void *parent, void *child);
static ngx_int_t ngx_http_expr_postconfiguration(ngx_conf_t *cf);

static char *ngx_http_expr(ngx_conf_t *cf, ngx_command_t *cmd, void *conf);
static char *ngx_http_expr_when(ngx_conf_t *cf, ngx_command_t *cmd, void *conf);

#if !(NGX_EXT)
static char *ngx_http_expr_set_complex_value_msec_slot(ngx_conf_t *cf,
    ngx_command_t *cmd, void *conf);
static char *ngx_http_expr_set_complex_value_sec_slot(ngx_conf_t *cf,
    ngx_command_t *cmd, void *conf);
static char *ngx_http_expr_set_complex_value_time_slot(ngx_conf_t *cf,
    ngx_command_t *cmd, void *conf, ngx_uint_t is_sec);
static ngx_msec_t ngx_http_expr_complex_value_msec(ngx_http_request_t *r,
    ngx_http_complex_value_t *val, ngx_msec_t default_value);
static time_t ngx_http_expr_complex_value_sec(ngx_http_request_t *r,
    ngx_http_complex_value_t *val, time_t default_value);
#endif

static ngx_http_expr_scope_entry_t *ngx_http_expr_find_entry(
    ngx_http_expr_loc_conf_t *conf, ngx_expr_id_t id);
static ngx_int_t ngx_http_expr_compile_value(ngx_conf_t *cf,
    ngx_str_t *value, ngx_http_complex_value_t *complex_value);
static ngx_http_expr_func_t *ngx_http_expr_find_func(
    ngx_str_t *name, ngx_uint_t *negative);
static ngx_int_t ngx_http_expr_parse_list(ngx_conf_t *cf,
    ngx_http_expr_def_t *definition, ngx_uint_t first);
static ngx_int_t ngx_http_expr_parse_definition(ngx_conf_t *cf,
    ngx_http_expr_main_conf_t *cmcf,
    ngx_http_expr_func_t *func,
    ngx_http_expr_def_t *definition, ngx_uint_t first);
static ngx_int_t ngx_http_expr_parse_logic(ngx_conf_t *cf,
    ngx_http_expr_main_conf_t *cmcf,
    ngx_http_expr_def_t *definition, ngx_uint_t first);
static ngx_int_t ngx_http_expr_parse_time(ngx_conf_t *cf,
    ngx_http_expr_def_t *definition, ngx_uint_t first);
static ngx_int_t ngx_http_expr_parse_ip_range(ngx_conf_t *cf,
    ngx_http_expr_def_t *definition, ngx_uint_t first);

static ngx_int_t ngx_http_expr_finalize_scope(ngx_conf_t *cf,
    ngx_http_expr_loc_conf_t *conf,
    ngx_http_expr_loc_conf_t *parent);
static ngx_int_t ngx_http_expr_detect_cycles(ngx_conf_t *cf,
    ngx_http_expr_main_conf_t *cmcf,
    ngx_http_expr_loc_conf_t *conf);
static ngx_int_t ngx_http_expr_visit(ngx_conf_t *cf,
    ngx_http_expr_main_conf_t *cmcf,
    ngx_http_expr_loc_conf_t *conf, ngx_expr_id_t id,
    u_char *state);

static ngx_int_t ngx_http_expr_eval_id(ngx_http_request_t *r,
    ngx_expr_id_t id, ngx_uint_t depth);
static ngx_int_t ngx_http_expr_logic_handler(ngx_http_request_t *r,
    ngx_http_expr_def_t *definition, ngx_uint_t depth);
static ngx_int_t ngx_http_expr_bool_handler(ngx_http_request_t *r,
    ngx_http_expr_def_t *definition, ngx_uint_t depth);
static ngx_int_t ngx_http_expr_string_handler(ngx_http_request_t *r,
    ngx_http_expr_def_t *definition, ngx_uint_t depth);
static ngx_int_t ngx_http_expr_number_handler(ngx_http_request_t *r,
    ngx_http_expr_def_t *definition, ngx_uint_t depth);
static ngx_int_t ngx_http_expr_time_handler(ngx_http_request_t *r,
    ngx_http_expr_def_t *definition, ngx_uint_t depth);
static ngx_int_t ngx_http_expr_ip_handler(ngx_http_request_t *r,
    ngx_http_expr_def_t *definition, ngx_uint_t depth);
#if (nginx_version >= 1031005 || NGX_CJSON)
static ngx_int_t ngx_http_expr_json_handler(ngx_http_request_t *r,
    ngx_http_expr_def_t *definition, ngx_uint_t depth);
#endif


static ngx_http_expr_func_t  ngx_http_expr_funcs[] = {

    { ngx_string("not"),
      ngx_http_expr_logic_handler,
      NGX_EXPR_FUNC_NOT,
      1, 1,
      NGX_EXPR_NO_IGNORE_CASE },

    { ngx_string("and"),
      ngx_http_expr_logic_handler,
      NGX_EXPR_FUNC_AND,
      2, NGX_EXPR_MAX_ARGS,
      NGX_EXPR_NO_IGNORE_CASE },

    { ngx_string("or"),
      ngx_http_expr_logic_handler,
      NGX_EXPR_FUNC_OR,
      2, NGX_EXPR_MAX_ARGS,
      NGX_EXPR_NO_IGNORE_CASE },

    { ngx_string("bool"),
      ngx_http_expr_bool_handler,
      NGX_EXPR_FUNC_BOOL,
      1, 1,
      NGX_EXPR_NO_IGNORE_CASE },

    { ngx_string("is_empty"),
      ngx_http_expr_string_handler,
      NGX_EXPR_FUNC_IS_EMPTY,
      1, 1,
      NGX_EXPR_NO_IGNORE_CASE },

    { ngx_string("str_eq"),
      ngx_http_expr_string_handler,
      NGX_EXPR_FUNC_STR_EQ,
      2, 2,
      NGX_EXPR_ALLOW_IGNORE_CASE },

    { ngx_string("str_starts_with"),
      ngx_http_expr_string_handler,
      NGX_EXPR_FUNC_STR_STARTS_WITH,
      2, 2,
      NGX_EXPR_ALLOW_IGNORE_CASE },

    { ngx_string("str_ends_with"),
      ngx_http_expr_string_handler,
      NGX_EXPR_FUNC_STR_ENDS_WITH,
      2, 2,
      NGX_EXPR_ALLOW_IGNORE_CASE },

    { ngx_string("str_contains"),
      ngx_http_expr_string_handler,
      NGX_EXPR_FUNC_STR_CONTAINS,
      2, 2,
      NGX_EXPR_ALLOW_IGNORE_CASE },

    { ngx_string("str_regex_match"),
      ngx_http_expr_string_handler,
      NGX_EXPR_FUNC_STR_REGEX_MATCH,
      2, 2,
      NGX_EXPR_ALLOW_IGNORE_CASE },

    { ngx_string("str_in"),
      ngx_http_expr_string_handler,
      NGX_EXPR_FUNC_STR_IN,
      2, NGX_EXPR_MAX_ARGS,
      NGX_EXPR_ALLOW_IGNORE_CASE },

    { ngx_string("is_num"),
      ngx_http_expr_number_handler,
      NGX_EXPR_FUNC_IS_NUM,
      1, 1,
      NGX_EXPR_NO_IGNORE_CASE },

    { ngx_string("num_eq"),
      ngx_http_expr_number_handler,
      NGX_EXPR_FUNC_NUM_EQ,
      2, 2,
      NGX_EXPR_NO_IGNORE_CASE },

    { ngx_string("num_lt"),
      ngx_http_expr_number_handler,
      NGX_EXPR_FUNC_NUM_LT,
      2, 2,
      NGX_EXPR_NO_IGNORE_CASE },

    { ngx_string("num_le"),
      ngx_http_expr_number_handler,
      NGX_EXPR_FUNC_NUM_LE,
      2, 2,
      NGX_EXPR_NO_IGNORE_CASE },

    { ngx_string("num_gt"),
      ngx_http_expr_number_handler,
      NGX_EXPR_FUNC_NUM_GT,
      2, 2,
      NGX_EXPR_NO_IGNORE_CASE },

    { ngx_string("num_ge"),
      ngx_http_expr_number_handler,
      NGX_EXPR_FUNC_NUM_GE,
      2, 2,
      NGX_EXPR_NO_IGNORE_CASE },

    { ngx_string("num_range"),
      ngx_http_expr_number_handler,
      NGX_EXPR_FUNC_NUM_RANGE,
      2, 3,
      NGX_EXPR_NO_IGNORE_CASE },

    { ngx_string("num_in"),
      ngx_http_expr_number_handler,
      NGX_EXPR_FUNC_NUM_IN,
      2, NGX_EXPR_MAX_ARGS,
      NGX_EXPR_NO_IGNORE_CASE },

    { ngx_string("time_range"),
      ngx_http_expr_time_handler,
      NGX_EXPR_FUNC_TIME_RANGE,
      NGX_EXPR_NO_ARGS, 9,
      NGX_EXPR_NO_IGNORE_CASE },

    { ngx_string("is_ip"),
      ngx_http_expr_ip_handler,
      NGX_EXPR_FUNC_IS_IP,
      1, 1,
      NGX_EXPR_NO_IGNORE_CASE },

    { ngx_string("is_cidr"),
      ngx_http_expr_ip_handler,
      NGX_EXPR_FUNC_IS_CIDR,
      1, 1,
      NGX_EXPR_NO_IGNORE_CASE },

    { ngx_string("ip_range"),
      ngx_http_expr_ip_handler,
      NGX_EXPR_FUNC_IP_RANGE,
      2, NGX_EXPR_MAX_ARGS,
      NGX_EXPR_NO_IGNORE_CASE },

#if (nginx_version >= 1031005 || NGX_CJSON)
    { ngx_string("is_json"),
      ngx_http_expr_json_handler,
      NGX_EXPR_FUNC_IS_JSON,
      1, 1,
      NGX_EXPR_NO_IGNORE_CASE },
#endif

    /* Symbol aliases follow the canonical, enum-indexed entries. */
    { ngx_string("="),
      ngx_http_expr_string_handler,
      NGX_EXPR_FUNC_STR_EQ,
      2, 2,
      NGX_EXPR_ALLOW_IGNORE_CASE },

    { ngx_string("^~"),
      ngx_http_expr_string_handler,
      NGX_EXPR_FUNC_STR_STARTS_WITH,
      2, 2,
      NGX_EXPR_ALLOW_IGNORE_CASE },

    { ngx_string("~$"),
      ngx_http_expr_string_handler,
      NGX_EXPR_FUNC_STR_ENDS_WITH,
      2, 2,
      NGX_EXPR_ALLOW_IGNORE_CASE },

    { ngx_string("~"),
      ngx_http_expr_string_handler,
      NGX_EXPR_FUNC_STR_REGEX_MATCH,
      2, 2,
      NGX_EXPR_ALLOW_IGNORE_CASE },

    { ngx_string("~*"),
      ngx_http_expr_string_handler,
      NGX_EXPR_FUNC_STR_REGEX_MATCH,
      2, 2,
      NGX_EXPR_ALLOW_IGNORE_CASE },

    { ngx_string("=="),
      ngx_http_expr_number_handler,
      NGX_EXPR_FUNC_NUM_EQ,
      2, 2,
      NGX_EXPR_NO_IGNORE_CASE },

    { ngx_string("<"),
      ngx_http_expr_number_handler,
      NGX_EXPR_FUNC_NUM_LT,
      2, 2,
      NGX_EXPR_NO_IGNORE_CASE },

    { ngx_string("<="),
      ngx_http_expr_number_handler,
      NGX_EXPR_FUNC_NUM_LE,
      2, 2,
      NGX_EXPR_NO_IGNORE_CASE },

    { ngx_string(">"),
      ngx_http_expr_number_handler,
      NGX_EXPR_FUNC_NUM_GT,
      2, 2,
      NGX_EXPR_NO_IGNORE_CASE },

    { ngx_string(">="),
      ngx_http_expr_number_handler,
      NGX_EXPR_FUNC_NUM_GE,
      2, 2,
      NGX_EXPR_NO_IGNORE_CASE },

    { ngx_null_string,
      NULL,
      NGX_EXPR_FUNC_INVALID,
      NGX_EXPR_NO_ARGS, NGX_EXPR_NO_ARGS,
      NGX_EXPR_NO_IGNORE_CASE }
};


static ngx_command_t  ngx_http_expr_commands[] = {

    { ngx_string("include"),
      NGX_HTTP_MAIN_WHEN_CONF|NGX_HTTP_SRV_WHEN_CONF|NGX_HTTP_LOC_WHEN_CONF
                            |NGX_CONF_TAKE1,
      ngx_conf_include,
      0,
      0,
      NULL },

    { ngx_string("expr"),
      NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_2MORE,
      ngx_http_expr,
      NGX_HTTP_LOC_CONF_OFFSET,
      0,
      NULL },

    { ngx_string("when"),
      NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF
                         |NGX_CONF_BLOCK|NGX_CONF_1MORE,
      ngx_http_expr_when,
      NGX_HTTP_LOC_CONF_OFFSET,
      0,
      NULL },

      ngx_null_command
};


static ngx_http_module_t  ngx_http_expr_module_ctx = {
    NULL,                               /* preconfiguration */
    ngx_http_expr_postconfiguration,    /* postconfiguration */

    ngx_http_expr_create_main_conf,     /* create main configuration */
    NULL,                               /* init main configuration */

    NULL,                               /* create server configuration */
    NULL,                               /* merge server configuration */

    ngx_http_expr_create_loc_conf,      /* create location conf */
    ngx_http_expr_merge_loc_conf        /* merge location conf */
};


ngx_module_t  ngx_http_expr_module = {
    NGX_MODULE_V1,
    &ngx_http_expr_module_ctx,          /* module context */
    ngx_http_expr_commands,             /* module directives */
    NGX_HTTP_MODULE,                    /* module type */
    NULL,                               /* init master */
    NULL,                               /* init module */
    NULL,                               /* init process */
    NULL,                               /* init thread */
    NULL,                               /* exit thread */
    NULL,                               /* exit process */
    NULL,                               /* exit master */
    NGX_MODULE_V1_PADDING
};


ngx_uint_t
ngx_http_expr_to_when_cmd_type(ngx_uint_t type)
{
    switch (type) {

    case NGX_HTTP_MAIN_CONF:
        return NGX_HTTP_MAIN_WHEN_CONF;

    case NGX_HTTP_SRV_CONF:
        return NGX_HTTP_SRV_WHEN_CONF;

    case NGX_HTTP_LOC_CONF:
        return NGX_HTTP_LOC_WHEN_CONF;

    default:
        return 0;
    }
}


ngx_uint_t
ngx_http_expr_from_when_cmd_type(ngx_uint_t type)
{
    switch (type) {

    case NGX_HTTP_MAIN_WHEN_CONF:
        return NGX_HTTP_MAIN_CONF;

    case NGX_HTTP_SRV_WHEN_CONF:
        return NGX_HTTP_SRV_CONF;

    case NGX_HTTP_LOC_WHEN_CONF:
        return NGX_HTTP_LOC_CONF;

    default:
        return type;
    }
}


static ngx_http_expr_func_t *
ngx_http_expr_find_func(ngx_str_t *name, ngx_uint_t *negative)
{
    ngx_str_t                     base;
    ngx_http_expr_func_t         *func;

    base = *name;
    *negative = 0;

    if (name->len > 1 && name->data[0] == '!') {
        if (name->data[1] == '!') {
            return NULL;
        }

        base.len--;
        base.data++;
        *negative = 1;
    }

    for (func = ngx_http_expr_funcs; func->name.len; func++) {
        if (func->name.len == base.len
            && ngx_strncmp(func->name.data, base.data, base.len) == 0)
        {
            if (*negative && func->type <= NGX_EXPR_FUNC_LOGIC_LAST) {
                return NULL;
            }

            return func;
        }
    }

    return NULL;
}


static void *
ngx_http_expr_create_main_conf(ngx_conf_t *cf)
{
    ngx_http_expr_main_conf_t  *conf;

    conf = ngx_pcalloc(cf->pool, sizeof(ngx_http_expr_main_conf_t));
    if (conf == NULL) {
        return NULL;
    }

    if (ngx_expr_registry_init(cf->pool, &conf->registry) != NGX_OK) {
        return NULL;
    }

    return conf;
}


static void *
ngx_http_expr_create_loc_conf(ngx_conf_t *cf)
{
    ngx_http_expr_loc_conf_t  *conf;

    conf = ngx_pcalloc(cf->pool, sizeof(ngx_http_expr_loc_conf_t));
    if (conf == NULL) {
        return NULL;
    }

    return conf;
}


static ngx_http_expr_scope_entry_t *
ngx_http_expr_find_entry(ngx_http_expr_loc_conf_t *conf, ngx_expr_id_t id)
{
    ngx_uint_t                    offset;
    ngx_http_expr_scope_entry_t  *entry;

    offset = ngx_expr_id_find(conf->index, id);
    if (offset == NGX_CONF_UNSET_UINT) {
        return NULL;
    }

    entry = conf->entries.elts;

    return &entry[offset];
}


static ngx_int_t
ngx_http_expr_compile_value(ngx_conf_t *cf, ngx_str_t *value,
    ngx_http_complex_value_t *complex_value)
{
    ngx_http_compile_complex_value_t   ccv;

    ngx_memzero(&ccv, sizeof(ngx_http_compile_complex_value_t));
    ngx_memzero(complex_value, sizeof(ngx_http_complex_value_t));

    ccv.cf = cf;
    ccv.value = value;
    ccv.complex_value = complex_value;

    return ngx_http_compile_complex_value(&ccv);
}


static ngx_int_t
ngx_http_expr_parse_logic(ngx_conf_t *cf,
    ngx_http_expr_main_conf_t *cmcf,
    ngx_http_expr_def_t *definition, ngx_uint_t first)
{
    ngx_uint_t   n;

    n = cf->args->nelts - first;
    if (ngx_array_init(&definition->u.terms, cf->pool, n,
                       sizeof(ngx_expr_term_t)) != NGX_OK)
    {
        return NGX_ERROR;
    }

    return ngx_expr_parse_terms(cf, &cmcf->registry, first,
                                     &definition->u.terms);
}


static ngx_int_t
ngx_http_expr_parse_time(ngx_conf_t *cf,
    ngx_http_expr_def_t *definition, ngx_uint_t first)
{
    ngx_str_t                     part, *value;
    ngx_int_t                     gmt_offset, rc;
    ngx_uint_t                    i, timezone_set;
    ngx_http_expr_time_t         *time;

    time = ngx_pcalloc(cf->pool, sizeof(ngx_http_expr_time_t));
    if (time == NULL) {
        return NGX_ERROR;
    }

    time->use_local_time = 1;
    definition->u.time = time;
    value = cf->args->elts;
    timezone_set = 0;
    i = first;

    if (i < cf->args->nelts
        && ngx_strchr(value[i].data, '=') == NULL
        && !(value[i].len >= 3
             && ngx_strncmp(value[i].data, "gmt", 3) == 0))
    {
        if (ngx_http_expr_compile_value(cf, &value[i],
                                             &time->timestamp) != NGX_OK)
        {
            return NGX_ERROR;
        }

        time->has_timestamp = 1;
        i++;
    }

    for ( /* void */ ; i < cf->args->nelts; i++) {
        rc = ngx_expr_parse_timezone(cf, &value[i], &gmt_offset);
        if (rc == NGX_OK) {
            if (timezone_set) {
                ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                                   "duplicate time zone \"%V\"", &value[i]);
                return NGX_ERROR;
            }

            timezone_set = 1;
            time->use_local_time = 0;
            time->gmt_offset = gmt_offset;
            continue;
        }

        if (rc == NGX_ERROR) {
            return NGX_ERROR;
        }

#define ngx_http_expr_time_field(prefix, member, low, high)                   \
        if (value[i].len > sizeof(prefix) - 1                                \
            && ngx_strncmp(value[i].data, prefix, sizeof(prefix) - 1) == 0)  \
        {                                                                    \
            part.data = value[i].data + sizeof(prefix) - 1;                  \
            part.len = value[i].len - (sizeof(prefix) - 1);                  \
            if (ngx_expr_set_time_range(cf, &time->member, &part,             \
                                              low, high, prefix)             \
                != NGX_OK)                                                   \
            {                                                                \
                return NGX_ERROR;                                            \
            }                                                                \
            continue;                                                        \
        }

        ngx_http_expr_time_field("year=", year, 1970, 9999)
        ngx_http_expr_time_field("month=", month, 1, 12)
        ngx_http_expr_time_field("day=", day, 1, 31)
        ngx_http_expr_time_field("wday=", wday, 0, 6)
        ngx_http_expr_time_field("hour=", hour, 0, 23)
        ngx_http_expr_time_field("min=", min, 0, 59)
        ngx_http_expr_time_field("sec=", sec, 0, 59)

#undef ngx_http_expr_time_field

        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "invalid time_range parameter \"%V\"", &value[i]);
        return NGX_ERROR;
    }

    return NGX_OK;
}


static ngx_int_t
ngx_http_expr_parse_ip_range(ngx_conf_t *cf,
    ngx_http_expr_def_t *definition, ngx_uint_t first)
{
    ngx_str_t   *value;

    value = cf->args->elts;

    if (ngx_http_expr_compile_value(cf, &value[first],
                                         &definition->u.ip_range.value)
        != NGX_OK)
    {
        return NGX_ERROR;
    }

    return ngx_expr_parse_ip_ranges(cf, first + 1,
                                         &definition->u.ip_range.ranges);
}


static ngx_int_t
ngx_http_expr_parse_list(ngx_conf_t *cf, ngx_http_expr_def_t *definition,
    ngx_uint_t first)
{
    ngx_int_t                  rc;
    ngx_uint_t                 i, n, dynamic;
    ngx_str_t                 *value, *literal;
    ngx_http_complex_value_t  *values;

    value = cf->args->elts;

    if (ngx_http_expr_compile_value(cf, &value[first],
                                    &definition->u.list.value) != NGX_OK)
    {
        return NGX_ERROR;
    }

    n = cf->args->nelts - first - 1;
    values = ngx_palloc(cf->temp_pool, n * sizeof(ngx_http_complex_value_t));
    literal = ngx_palloc(cf->temp_pool, n * sizeof(ngx_str_t));
    if (values == NULL || literal == NULL) {
        return NGX_ERROR;
    }

    dynamic = 0;

    for (i = 0; i < n; i++) {
        if (ngx_http_expr_compile_value(cf, &value[first + i + 1], &values[i])
            != NGX_OK)
        {
            return NGX_ERROR;
        }

        dynamic |= (values[i].lengths != NULL);
        literal[i] = values[i].value;
    }

    if (!dynamic) {
        rc = ngx_expr_set_create(cf, literal, n,
                                 definition->func->type == NGX_EXPR_FUNC_NUM_IN,
                                 definition->ignore_case,
                                 &definition->u.list.set);
        if (rc != NGX_DECLINED) {
            return rc;
        }
    }

    if (ngx_array_init(&definition->u.list.list_values, cf->pool, n,
                       sizeof(ngx_http_complex_value_t)) != NGX_OK)
    {
        return NGX_ERROR;
    }

    ngx_memcpy(definition->u.list.list_values.elts, values,
               n * sizeof(ngx_http_complex_value_t));
    definition->u.list.list_values.nelts = n;

    return NGX_OK;
}


static ngx_int_t
ngx_http_expr_parse_definition(ngx_conf_t *cf,
    ngx_http_expr_main_conf_t *cmcf,
    ngx_http_expr_func_t *func,
    ngx_http_expr_def_t *definition, ngx_uint_t first)
{
    ngx_str_t                   *value;
    ngx_uint_t                   argc, i;
#if (NGX_PCRE)
    u_char                       errstr[NGX_MAX_CONF_ERRSTR];
    ngx_regex_compile_t          rc;
#endif

    value = cf->args->elts;
    definition->func = func;

    if (func->name.len == 2
        && ngx_strncmp(func->name.data, "~*", 2) == 0)
    {
        definition->ignore_case = 1;
    }

    if (func->allow_ignore_case && first < cf->args->nelts
        && value[first].len == 2
        && ngx_strncmp(value[first].data, "-i", 2) == 0)
    {
        definition->ignore_case = 1;
        first++;
    }

    argc = cf->args->nelts - first;
    if (argc < func->min_args || argc > func->max_args) {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "invalid number of arguments for expr "
                           "type \"%V\"",
                           &func->name);
        return NGX_ERROR;
    }

    if (func->type >= NGX_EXPR_FUNC_LOGIC_FIRST
        && func->type <= NGX_EXPR_FUNC_LOGIC_LAST)
    {
        return ngx_http_expr_parse_logic(cf, cmcf, definition, first);
    }

    if (func->type == NGX_EXPR_FUNC_BOOL) {
        if (value[first].len == 4
            && ngx_strncmp(value[first].data, "true", 4) == 0)
        {
            definition->bool_value = 1;
            return NGX_OK;
        }

        if (value[first].len == 5
            && ngx_strncmp(value[first].data, "false", 5) == 0)
        {
            definition->bool_value = 0;
            return NGX_OK;
        }

        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "invalid bool value \"%V\"; "
                           "expected \"true\" or \"false\"",
                           &value[first]);
        return NGX_ERROR;
    }

    if (func->type == NGX_EXPR_FUNC_TIME_RANGE) {
        return ngx_http_expr_parse_time(cf, definition, first);
    }

    if (func->type == NGX_EXPR_FUNC_IP_RANGE) {
        return ngx_http_expr_parse_ip_range(cf, definition, first);
    }

    if (func->type == NGX_EXPR_FUNC_STR_IN
        || func->type == NGX_EXPR_FUNC_NUM_IN)
    {
        return ngx_http_expr_parse_list(cf, definition, first);
    }

    if (func->type == NGX_EXPR_FUNC_STR_REGEX_MATCH) {
#if (NGX_PCRE)
        if (ngx_http_expr_compile_value(cf, &value[first],
                                        &definition->u.regex_match.value)
            != NGX_OK)
        {
            return NGX_ERROR;
        }

        ngx_memzero(&rc, sizeof(ngx_regex_compile_t));
        rc.pattern = value[first + 1];
        rc.pool = cf->pool;
        rc.err.len = NGX_MAX_CONF_ERRSTR;
        rc.err.data = errstr;
        if (definition->ignore_case) {
            rc.options = NGX_REGEX_CASELESS;
        }

        definition->u.regex_match.regex = ngx_http_regex_compile(cf, &rc);
        return (definition->u.regex_match.regex != NULL)
                   ? NGX_OK : NGX_ERROR;
#else
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "expr type \"str_regex_match\" requires PCRE");
        return NGX_ERROR;
#endif
    }

    for (i = 0; i < argc; i++) {
        if (ngx_http_expr_compile_value(cf, &value[first + i],
                                        &definition->u.values[i])
            != NGX_OK)
        {
            return NGX_ERROR;
        }
    }

    return NGX_OK;
}


static char *
ngx_http_expr(ngx_conf_t *cf, ngx_command_t *cmd, void *conf)
{
    ngx_http_expr_loc_conf_t  *clcf = conf;

    ngx_str_t                           *value;
    ngx_expr_id_t                        expr_id;
    ngx_http_expr_def_t                 *definition, **slot;
    ngx_expr_name_t                     *name;
    ngx_http_expr_main_conf_t           *cmcf;
    ngx_http_expr_func_t                *func, *modifier;
    ngx_http_expr_scope_entry_t         *entry;
    ngx_uint_t                           first, modifier_negative, negative;

    (void) cmd;

    value = cf->args->elts;
    cmcf = ngx_http_conf_get_module_main_conf(cf, ngx_http_expr_module);
    if (cmcf == NULL) {
        return NGX_CONF_ERROR;
    }

    name = ngx_expr_get_name(cf, &cmcf->registry, &value[1]);
    if (name == NULL) {
        return NGX_CONF_ERROR;
    }

    expr_id = name->id;

    first = 3;
    func = ngx_http_expr_find_func(&value[2], &negative);
    if (func == NULL) {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "unsupported expr type \"%V\"", &value[2]);
        return NGX_CONF_ERROR;
    }

    if (func->type == NGX_EXPR_FUNC_NOT && cf->args->nelts > 3) {
        modifier = ngx_http_expr_find_func(&value[3], &modifier_negative);
        if (modifier != NULL
            && modifier->type > NGX_EXPR_FUNC_LOGIC_LAST)
        {
            func = modifier;
            negative = !modifier_negative;
            first = 4;
        }
    }

    entry = ngx_http_expr_find_entry(clcf, expr_id);
    if (entry != NULL && entry->type != func->type) {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "expr \"%V\" has conflicting types \"%V\" "
                           "and \"%V\" in the same scope",
                           &value[1],
                           &ngx_http_expr_funcs[entry->type].name,
                           &func->name);
        return NGX_CONF_ERROR;
    }

    definition = ngx_pcalloc(cf->pool, sizeof(ngx_http_expr_def_t));
    if (definition == NULL) {
        return NGX_CONF_ERROR;
    }

    definition->negative = negative;

    if (ngx_http_expr_parse_definition(cf, cmcf, func, definition,
                                       first)
        != NGX_OK)
    {
        return NGX_CONF_ERROR;
    }

    if (entry == NULL) {
        if (clcf->entries.elts == NULL
            && ngx_array_init(&clcf->entries, cf->pool, 1,
                              sizeof(ngx_http_expr_scope_entry_t)) != NGX_OK)
        {
            return NGX_CONF_ERROR;
        }

        if (ngx_expr_id_add(cf, &clcf->index, expr_id, clcf->entries.nelts)
            != NGX_OK)
        {
            return NGX_CONF_ERROR;
        }

        entry = ngx_array_push(&clcf->entries);
        if (entry == NULL) {
            return NGX_CONF_ERROR;
        }

        entry->id = expr_id;
        entry->type = func->type;
        if (ngx_array_init(&entry->definitions, cf->pool, 1,
                           sizeof(ngx_http_expr_def_t *)) != NGX_OK)
        {
            clcf->entries.nelts--;
            return NGX_CONF_ERROR;
        }
    }

    slot = ngx_array_push(&entry->definitions);
    if (slot == NULL) {
        return NGX_CONF_ERROR;
    }

    *slot = definition;
    name = cmcf->registry.names.elts;
    name[expr_id].defined = 1;

    return NGX_CONF_OK;
}


static char *
ngx_http_expr_when(ngx_conf_t *cf, ngx_command_t *cmd, void *conf)
{
    ngx_uint_t                         saved_cmd_type, when_type;
    ngx_array_t                        terms;
    ngx_expr_when_id_t                 expr_id, saved_expr_id;
    ngx_http_expr_main_conf_t         *cmcf;
    char                              *rv;
    ngx_expr_registry_t               *registry;

    (void) cmd;
    (void) conf;

    cmcf = ngx_http_conf_get_module_main_conf(cf, ngx_http_expr_module);
    if (cmcf == NULL) {
        return NGX_CONF_ERROR;
    }

    if (ngx_array_init(&terms, cf->temp_pool, cf->args->nelts - 1,
                       sizeof(ngx_expr_term_t)) != NGX_OK)
    {
        return NGX_CONF_ERROR;
    }

    if (ngx_expr_parse_terms(cf, &cmcf->registry, 1, &terms) != NGX_OK) {
        return NGX_CONF_ERROR;
    }

    registry = &cmcf->registry;
    expr_id = ngx_expr_get_when_id(cf, registry, &terms);
    if (expr_id == NGX_EXPR_NO_WHEN_ID) {
        return NGX_CONF_ERROR;
    }

    saved_cmd_type = cf->cmd_type;
    when_type = ngx_http_expr_to_when_cmd_type(saved_cmd_type);
    if (when_type == 0) {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "when is not allowed in this context");
        return NGX_CONF_ERROR;
    }

    saved_expr_id = ngx_expr_get_current_when_id();
    ngx_expr_set_current_when_id(expr_id);
    cf->cmd_type = when_type;

    rv = ngx_conf_parse(cf, NULL);

    cf->cmd_type = saved_cmd_type;
    ngx_expr_set_current_when_id(saved_expr_id);

    return rv;
}


static ngx_int_t
ngx_http_expr_visit(ngx_conf_t *cf,
    ngx_http_expr_main_conf_t *cmcf,
    ngx_http_expr_loc_conf_t *conf, ngx_expr_id_t id,
    u_char *state)
{
    ngx_uint_t                    i, j;
    ngx_expr_term_t              *term;
    ngx_expr_name_t              *name;
    ngx_http_expr_def_t         **definition;
    ngx_http_expr_scope_entry_t  *entry;

    entry = ngx_expr_index_get(&conf->effective, id);
    if (entry == NULL) {
        return NGX_OK;
    }

    if (state[id] == 2) {
        return NGX_OK;
    }

    if (state[id] == 1) {
        name = cmcf->registry.names.elts;
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "cycle detected in expr \"%V\"",
                           &name[id].name);
        return NGX_ERROR;
    }

    state[id] = 1;
    definition = entry->definitions.elts;

    for (i = 0; i < entry->definitions.nelts; i++) {
        if (definition[i]->func->type < NGX_EXPR_FUNC_LOGIC_FIRST
            || definition[i]->func->type > NGX_EXPR_FUNC_LOGIC_LAST)
        {
            continue;
        }

        term = definition[i]->u.terms.elts;
        for (j = 0; j < definition[i]->u.terms.nelts; j++) {
            if (ngx_http_expr_visit(cf, cmcf, conf,
                                    term[j].expr_id, state)
                != NGX_OK)
            {
                return NGX_ERROR;
            }
        }
    }

    state[id] = 2;
    return NGX_OK;
}


static ngx_int_t
ngx_http_expr_detect_cycles(ngx_conf_t *cf,
    ngx_http_expr_main_conf_t *cmcf,
    ngx_http_expr_loc_conf_t *conf)
{
    u_char     *state;
    ngx_uint_t  i;

    if (conf->effective.nelts == 0) {
        return NGX_OK;
    }

    state = cmcf->cycle_state;
    if (state == NULL) {
        state = ngx_palloc(cf->temp_pool, conf->effective.nelts);
        if (state == NULL) {
            return NGX_ERROR;
        }

        cmcf->cycle_state = state;
    }

    ngx_memzero(state, conf->effective.nelts);

    for (i = 0; i < conf->effective.nelts; i++) {
        if (ngx_http_expr_visit(cf, cmcf, conf, i, state) != NGX_OK) {
            return NGX_ERROR;
        }
    }

    return NGX_OK;
}


static ngx_int_t
ngx_http_expr_finalize_scope(ngx_conf_t *cf,
    ngx_http_expr_loc_conf_t *conf, ngx_http_expr_loc_conf_t *parent)
{
    ngx_uint_t                    i;
    ngx_expr_index_t             *inherited;
    ngx_http_expr_main_conf_t    *cmcf;
    ngx_http_expr_scope_entry_t  *entry;

    if (conf->finalized) {
        return NGX_OK;
    }

    if (parent != NULL && conf->entries.nelts == 0) {
        conf->effective = parent->effective;
        conf->finalized = 1;
        return NGX_OK;
    }

    cmcf = ngx_http_conf_get_module_main_conf(cf, ngx_http_expr_module);
    if (cmcf == NULL) {
        return NGX_ERROR;
    }

    inherited = parent ? &parent->effective : NULL;

    if (ngx_expr_index_init(cf, &conf->effective, inherited,
                            cmcf->registry.names.nelts) != NGX_OK)
    {
        return NGX_ERROR;
    }

    entry = conf->entries.elts;

    for (i = 0; i < conf->entries.nelts; i++) {
        if (ngx_expr_index_set(cf, &conf->effective, inherited,
                               entry[i].id, &entry[i]) != NGX_OK)
        {
            return NGX_ERROR;
        }
    }

    if (ngx_http_expr_detect_cycles(cf, cmcf, conf) != NGX_OK) {
        return NGX_ERROR;
    }

    conf->index = NULL;
    conf->finalized = 1;

    return NGX_OK;
}


static char *
ngx_http_expr_merge_loc_conf(ngx_conf_t *cf, void *parent, void *child)
{
    ngx_http_expr_loc_conf_t   *prev = parent;
    ngx_http_expr_loc_conf_t   *conf = child;

    if (!prev->finalized
        && ngx_http_expr_finalize_scope(cf, prev, NULL) != NGX_OK)
    {
        return NGX_CONF_ERROR;
    }

    if (ngx_http_expr_finalize_scope(cf, conf, prev) != NGX_OK) {
        return NGX_CONF_ERROR;
    }

    return NGX_CONF_OK;
}


static ngx_int_t
ngx_http_expr_postconfiguration(ngx_conf_t *cf)
{
    ngx_int_t                   rc;
    ngx_http_expr_main_conf_t  *cmcf;
    ngx_http_expr_loc_conf_t   *clcf;

    cmcf = ngx_http_conf_get_module_main_conf(cf, ngx_http_expr_module);
    clcf = ngx_http_conf_get_module_loc_conf(cf, ngx_http_expr_module);

    if (cmcf == NULL || clcf == NULL) {
        return NGX_ERROR;
    }

    if (ngx_expr_validate_names(cf, &cmcf->registry) != NGX_OK) {
        return NGX_ERROR;
    }

    rc = ngx_http_expr_finalize_scope(cf, clcf, NULL);

    cmcf->cycle_state = NULL;
    cmcf->registry.name_index = NULL;
    cmcf->registry.when_index = NULL;

    return rc;
}


static ngx_int_t
ngx_http_expr_apply_negation(ngx_http_expr_def_t *definition, ngx_int_t result)
{
    return definition->negative ? !result : result;
}


static ngx_int_t
ngx_http_expr_time_handler(ngx_http_request_t *r,
    ngx_http_expr_def_t *definition, ngx_uint_t depth)
{
    time_t                        now;
    ngx_tm_t                      tm;
    ngx_str_t                     value;
    ngx_int_t                     result;
    ngx_http_expr_time_t         *time;

    time = definition->u.time;
    now = ngx_time();

    if (time->has_timestamp) {
        if (ngx_http_complex_value(r, &time->timestamp, &value) != NGX_OK) {
            return 0;
        }

        now = ngx_atotm(value.data, value.len);
        if (now == (time_t) NGX_ERROR) {
            return 0;
        }
    }

    if (time->use_local_time) {
        ngx_localtime(now, &tm);

    } else {
        ngx_gmtime(now + time->gmt_offset, &tm);
    }

    result = ngx_expr_range_matches(&time->year, tm.ngx_tm_year)
             && ngx_expr_range_matches(&time->month, tm.ngx_tm_mon)
             && ngx_expr_range_matches(&time->day, tm.ngx_tm_mday)
             && ngx_expr_range_matches(&time->wday, tm.ngx_tm_wday)
             && ngx_expr_range_matches(&time->hour, tm.ngx_tm_hour)
             && ngx_expr_range_matches(&time->min, tm.ngx_tm_min)
             && ngx_expr_range_matches(&time->sec, tm.ngx_tm_sec);

    return ngx_http_expr_apply_negation(definition, result);
}


static ngx_int_t
ngx_http_expr_logic_handler(ngx_http_request_t *r,
    ngx_http_expr_def_t *definition, ngx_uint_t depth)
{
    ngx_int_t                cmp;
    ngx_uint_t               i;
    ngx_expr_term_t         *term;

    if (definition->func->type >= NGX_EXPR_FUNC_LOGIC_FIRST
        && definition->func->type <= NGX_EXPR_FUNC_LOGIC_LAST)
    {
        term = definition->u.terms.elts;

        if (definition->func->type == NGX_EXPR_FUNC_NOT) {
            cmp = ngx_http_expr_eval_id(r, term[0].expr_id, depth);
            if (term[0].negative) {
                cmp = !cmp;
            }

            cmp = !cmp;
            ngx_log_debug5(NGX_LOG_DEBUG_HTTP, r->connection->log, 0,
                           "expr logic, func:%ui ref:%ui negative:%ui "
                           "result:%i depth:%ui",
                           definition->func->type, term[0].expr_id,
                           term[0].negative, cmp, depth);
            return cmp;
        }

        for (i = 0; i < definition->u.terms.nelts; i++) {
            cmp = ngx_http_expr_eval_id(r, term[i].expr_id, depth);
            if (term[i].negative) {
                cmp = !cmp;
            }

            if (definition->func->type == NGX_EXPR_FUNC_AND && !cmp) {
                ngx_log_debug6(NGX_LOG_DEBUG_HTTP, r->connection->log, 0,
                               "expr logic short circuit, func:%ui "
                               "child:%ui ref:%ui negative:%ui result:%i "
                               "depth:%ui",
                               definition->func->type, i, term[i].expr_id,
                               term[i].negative, cmp, depth);
                return 0;
            }

            if (definition->func->type == NGX_EXPR_FUNC_OR && cmp) {
                ngx_log_debug6(NGX_LOG_DEBUG_HTTP, r->connection->log, 0,
                               "expr logic short circuit, func:%ui "
                               "child:%ui ref:%ui negative:%ui result:%i "
                               "depth:%ui",
                               definition->func->type, i, term[i].expr_id,
                               term[i].negative, cmp, depth);
                return 1;
            }
        }

        return definition->func->type == NGX_EXPR_FUNC_AND;
    }

    return 0;
}


static ngx_int_t
ngx_http_expr_bool_handler(ngx_http_request_t *r,
    ngx_http_expr_def_t *definition, ngx_uint_t depth)
{
    return ngx_http_expr_apply_negation(definition, definition->bool_value);
}


static ngx_int_t
ngx_http_expr_string_handler(ngx_http_request_t *r,
    ngx_http_expr_def_t *definition, ngx_uint_t depth)
{
    ngx_str_t                     a, b;
    ngx_int_t                     result;
    ngx_uint_t                    i;
    ngx_http_complex_value_t     *list_value;
    ngx_http_complex_value_t     *value;

    if (definition->func->type == NGX_EXPR_FUNC_STR_IN) {
        value = &definition->u.list.value;

    } else if (definition->func->type == NGX_EXPR_FUNC_STR_REGEX_MATCH) {
#if (NGX_PCRE)
        value = &definition->u.regex_match.value;
#else
        return 0;
#endif

    } else {
        value = &definition->u.values[0];
    }

    if (ngx_http_complex_value(r, value, &a) != NGX_OK) {
        return 0;
    }

    if (definition->func->type == NGX_EXPR_FUNC_IS_EMPTY) {
        return ngx_http_expr_apply_negation(definition, a.len == 0);
    }

    if (definition->func->type == NGX_EXPR_FUNC_STR_REGEX_MATCH) {
#if (NGX_PCRE)
        result = ngx_http_regex_exec(r, definition->u.regex_match.regex, &a);
        if (result == NGX_ERROR) {
            return 0;
        }

        return ngx_http_expr_apply_negation(definition, result >= 0);
#else
        return 0;
#endif
    }

    if (definition->func->type == NGX_EXPR_FUNC_STR_IN) {
        if (definition->u.list.set != NULL) {
            result = ngx_expr_set_match(definition->u.list.set, &a);
            if (result == NGX_ERROR) {
                return 0;
            }

            return ngx_http_expr_apply_negation(definition, result);
        }

        list_value = definition->u.list.list_values.elts;

        for (i = 0; i < definition->u.list.list_values.nelts; i++) {
            if (ngx_http_complex_value(r, &list_value[i], &b) != NGX_OK) {
                return 0;
            }

            if (ngx_expr_str_eq(&a, &b, definition->ignore_case)) {
                return ngx_http_expr_apply_negation(definition, 1);
            }
        }

        return ngx_http_expr_apply_negation(definition, 0);
    }

    if (ngx_http_complex_value(r, &definition->u.values[1], &b) != NGX_OK) {
        return 0;
    }

    switch (definition->func->type) {

    case NGX_EXPR_FUNC_STR_EQ:
        result = ngx_expr_str_eq(&a, &b, definition->ignore_case);
        break;

    case NGX_EXPR_FUNC_STR_STARTS_WITH:
        result = ngx_expr_str_starts_with(&a, &b, definition->ignore_case);
        break;

    case NGX_EXPR_FUNC_STR_ENDS_WITH:
        result = ngx_expr_str_ends_with(&a, &b, definition->ignore_case);
        break;

    case NGX_EXPR_FUNC_STR_CONTAINS:
        result = ngx_expr_str_contains(&a, &b, definition->ignore_case);
        break;

    default:
        return 0;
    }

    return ngx_http_expr_apply_negation(definition, result);
}


static ngx_int_t
ngx_http_expr_number_handler(ngx_http_request_t *r,
    ngx_http_expr_def_t *definition, ngx_uint_t depth)
{
    ngx_str_t                     a, b;
    ngx_expr_number_t             left, right;
    ngx_int_t                     result;
    ngx_uint_t                    i;
    ngx_http_complex_value_t     *list_value;
    ngx_http_complex_value_t     *value;

    if (definition->func->type == NGX_EXPR_FUNC_NUM_IN) {
        value = &definition->u.list.value;

    } else {
        value = &definition->u.values[0];
    }

    if (ngx_http_complex_value(r, value, &a) != NGX_OK) {
        return 0;
    }

    if (definition->func->type == NGX_EXPR_FUNC_IS_NUM) {
        result = ngx_expr_is_number(&a);

        return ngx_http_expr_apply_negation(definition, result);
    }

    if (definition->func->type == NGX_EXPR_FUNC_NUM_IN) {
        if (definition->u.list.set != NULL) {
            result = ngx_expr_set_match(definition->u.list.set, &a);
            if (result == NGX_ERROR) {
                return 0;
            }

            return ngx_http_expr_apply_negation(definition, result);
        }

        list_value = definition->u.list.list_values.elts;

        for (i = 0; i < definition->u.list.list_values.nelts; i++) {
            if (ngx_http_complex_value(r, &list_value[i], &b) != NGX_OK
                || (i == 0 && ngx_expr_parse_number(&a, &left) != NGX_OK)
                || ngx_expr_parse_number(&b, &right) != NGX_OK)
            {
                return 0;
            }

            if (ngx_expr_number_compare(&left, &right) == 0) {
                return ngx_http_expr_apply_negation(definition, 1);
            }
        }

        return ngx_http_expr_apply_negation(definition, 0);
    }

    if (ngx_http_complex_value(r, &definition->u.values[1], &b) != NGX_OK) {
        return 0;
    }

    if (definition->func->type == NGX_EXPR_FUNC_NUM_RANGE) {
        if (ngx_expr_parse_number(&a, &left) != NGX_OK) {
            return 0;
        }

        if (definition->u.values[2].value.data == NULL) {
            if (left.negative || ngx_expr_parse_number(&b, &right) != NGX_OK)
            {
                return 0;
            }

            result = ngx_expr_number_compare(&left, &right);
            return ngx_http_expr_apply_negation(definition, result <= 0);
        }

        if (ngx_expr_parse_number(&b, &right) != NGX_OK
            || ngx_expr_number_compare(&left, &right) < 0
            || ngx_http_complex_value(r, &definition->u.values[2], &b)
               != NGX_OK
            || ngx_expr_parse_number(&b, &right) != NGX_OK)
        {
            return 0;
        }

        result = ngx_expr_number_compare(&left, &right);
        return ngx_http_expr_apply_negation(definition, result <= 0);
    }

    if (ngx_expr_compare_numbers(&a, &b, &result) != NGX_OK) {
        return 0;
    }

    switch (definition->func->type) {

    case NGX_EXPR_FUNC_NUM_EQ:
        result = result == 0;
        break;

    case NGX_EXPR_FUNC_NUM_LT:
        result = result < 0;
        break;

    case NGX_EXPR_FUNC_NUM_LE:
        result = result <= 0;
        break;

    case NGX_EXPR_FUNC_NUM_GT:
        result = result > 0;
        break;

    case NGX_EXPR_FUNC_NUM_GE:
        result = result >= 0;
        break;

    default:
        return 0;
    }

    return ngx_http_expr_apply_negation(definition, result);
}


static ngx_int_t
ngx_http_expr_ip_handler(ngx_http_request_t *r,
    ngx_http_expr_def_t *definition, ngx_uint_t depth)
{
    ngx_str_t                     value;
    ngx_int_t                     result;
    ngx_expr_ip_t                 ip;
    ngx_http_complex_value_t     *complex_value;

    if (definition->func->type == NGX_EXPR_FUNC_IP_RANGE) {
        complex_value = &definition->u.ip_range.value;

    } else {
        complex_value = &definition->u.values[0];
    }

    if (ngx_http_complex_value(r, complex_value, &value) != NGX_OK) {
        return 0;
    }

    if (definition->func->type == NGX_EXPR_FUNC_IS_CIDR) {
        result = ngx_expr_is_cidr(&value);

        return ngx_http_expr_apply_negation(definition, result);
    }

    if (definition->func->type == NGX_EXPR_FUNC_IS_IP) {
        result = ngx_expr_parse_ip(&value, &ip) == NGX_OK;

        return ngx_http_expr_apply_negation(definition, result);
    }

    if (ngx_expr_parse_ip(&value, &ip) != NGX_OK) {
        return 0;
    }

    result = ngx_expr_ip_ranges_match(&ip, definition->u.ip_range.ranges);

    return ngx_http_expr_apply_negation(definition, result);
}


#if (nginx_version >= 1031005 || NGX_CJSON)

static ngx_int_t
ngx_http_expr_json_handler(ngx_http_request_t *r,
    ngx_http_expr_def_t *definition, ngx_uint_t depth)
{
    ngx_str_t   value;
    ngx_int_t   result;

    if (ngx_http_complex_value(r, &definition->u.values[0], &value)
        != NGX_OK)
    {
        return 0;
    }

    result = ngx_expr_is_json(r->pool, &value);

    return ngx_http_expr_apply_negation(definition, result);
}

#endif


static ngx_int_t
ngx_http_expr_eval_id(ngx_http_request_t *r, ngx_expr_id_t id, ngx_uint_t depth)
{
    ngx_int_t                     result;
    ngx_uint_t                    i;
    ngx_http_expr_def_t         **definition;
    ngx_http_expr_scope_entry_t  *entry;
    ngx_http_expr_main_conf_t    *cmcf;
    ngx_http_expr_loc_conf_t     *clcf;

    cmcf = ngx_http_get_module_main_conf(r, ngx_http_expr_module);
    clcf = ngx_http_get_module_loc_conf(r, ngx_http_expr_module);

    if (cmcf == NULL || clcf == NULL) {
        return 0;
    }

    entry = ngx_expr_index_get(&clcf->effective, id);
    if (entry == NULL) {
        return 0;
    }

    if (depth > cmcf->registry.names.nelts) {
        ngx_log_error(NGX_LOG_ERR, r->connection->log, 0,
                      "expr recursion guard triggered for id %ui", id);
        return 0;
    }

    definition = entry->definitions.elts;

    for (i = 0; i < entry->definitions.nelts; i++) {
        result = definition[i]->func->handler(r, definition[i], depth + 1);
        ngx_log_debug5(NGX_LOG_DEBUG_HTTP, r->connection->log, 0,
                       "expr definition, id:%ui item:%ui type:%ui "
                       "result:%i depth:%ui",
                       id, i, entry->type, result, depth);

        if (result) {
            ngx_log_debug2(NGX_LOG_DEBUG_HTTP, r->connection->log, 0,
                           "expr definitions OR short circuit, id:%ui "
                           "item:%ui",
                           id, i);
            return 1;
        }
    }

    return 0;
}


ngx_int_t
ngx_http_expr_get_result(ngx_http_request_t *r, ngx_expr_when_id_t expr_id)
{
    ngx_uint_t                         i;
    ngx_expr_term_t                   *term;
#if (NGX_DEBUG)
    ngx_expr_name_t                   *name;
#endif
    ngx_expr_when_t                   *expr;
    ngx_http_expr_main_conf_t         *cmcf;
    ngx_http_expr_loc_conf_t          *clcf;
    ngx_int_t                          result;
#if (NGX_DEBUG)
    ngx_uint_t                         type;
    ngx_http_expr_scope_entry_t       *entry;
#endif

    if (expr_id == NGX_EXPR_NO_WHEN_ID) {
        return NGX_EXPR_WHEN_HIT;
    }

    cmcf = ngx_http_get_module_main_conf(r, ngx_http_expr_module);
    clcf = ngx_http_get_module_loc_conf(r, ngx_http_expr_module);

    if (cmcf == NULL || clcf == NULL
        || expr_id >= cmcf->registry.expressions.nelts)
    {
        return NGX_EXPR_WHEN_MISS;
    }

    expr = cmcf->registry.expressions.elts;
    expr = &expr[expr_id];
    term = expr->terms.elts;
#if (NGX_DEBUG)
    name = cmcf->registry.names.elts;
#endif

    for (i = 0; i < expr->terms.nelts; i++) {
        result = ngx_http_expr_eval_id(r, term[i].expr_id, 0);
        if (term[i].negative) {
            result = !result;
        }

#if (NGX_DEBUG)
        if (r->connection->log->log_level & NGX_LOG_DEBUG_HTTP) {
            type = NGX_EXPR_FUNC_INVALID;
            entry = ngx_expr_index_get(&clcf->effective, term[i].expr_id);
            if (entry != NULL) {
                type = entry->type;
            }

            ngx_log_debug7(NGX_LOG_DEBUG_HTTP, r->connection->log, 0,
                           "when expression, expr:%ui term:%ui id:%ui "
                           "name:\"%V\" negative:%ui type:%ui result:%i",
                           expr_id, i, term[i].expr_id,
                           &name[term[i].expr_id].name, term[i].negative,
                           type, result);
        }
#endif

        if (!result) {
            ngx_log_debug2(NGX_LOG_DEBUG_HTTP, r->connection->log, 0,
                           "when expression AND short circuit, expr:%ui "
                           "term:%ui",
                           expr_id, i);
            return NGX_EXPR_WHEN_MISS;
        }
    }

    ngx_log_debug1(NGX_LOG_DEBUG_HTTP, r->connection->log, 0,
                   "when expression matched, expr:%ui", expr_id);
    return NGX_EXPR_WHEN_HIT;
}


char *
ngx_http_set_expr_complex_value_slot(ngx_conf_t *cf,
    ngx_command_t *cmd, void *conf)
{
    size_t   element_size, value_offset, expr_id_offset;

    element_size = sizeof(ngx_http_expr_complex_value_ctx_t);
    value_offset = offsetof(ngx_http_expr_complex_value_ctx_t, value);
    expr_id_offset = offsetof(ngx_http_expr_complex_value_ctx_t, expr_id);

    return ngx_expr_call_ptr_slot(cf, cmd, conf, element_size,
                                       value_offset, expr_id_offset,
                                       ngx_http_set_complex_value_slot);
}


char *
ngx_http_set_expr_complex_value_zero_slot(ngx_conf_t *cf,
    ngx_command_t *cmd, void *conf)
{
    size_t   element_size, value_offset, expr_id_offset;

    element_size = sizeof(ngx_http_expr_complex_value_ctx_t);
    value_offset = offsetof(ngx_http_expr_complex_value_ctx_t, value);
    expr_id_offset = offsetof(ngx_http_expr_complex_value_ctx_t, expr_id);

    return ngx_expr_call_ptr_slot(cf, cmd, conf, element_size,
                                       value_offset, expr_id_offset,
                                       ngx_http_set_complex_value_zero_slot);
}


char *
ngx_http_set_expr_complex_value_size_slot(ngx_conf_t *cf,
    ngx_command_t *cmd, void *conf)
{
    size_t   element_size, value_offset, expr_id_offset;

    element_size = sizeof(ngx_http_expr_complex_value_ctx_t);
    value_offset = offsetof(ngx_http_expr_complex_value_ctx_t, value);
    expr_id_offset = offsetof(ngx_http_expr_complex_value_ctx_t, expr_id);

    return ngx_expr_call_ptr_slot(cf, cmd, conf, element_size,
                                       value_offset, expr_id_offset,
                                       ngx_http_set_complex_value_size_slot);
}


char *
ngx_http_set_expr_complex_value_msec_slot(ngx_conf_t *cf,
    ngx_command_t *cmd, void *conf)
{
    size_t               element_size, value_offset, expr_id_offset;
    ngx_conf_handler_pt  setter;

    element_size = sizeof(ngx_http_expr_complex_value_ctx_t);
    value_offset = offsetof(ngx_http_expr_complex_value_ctx_t, value);
    expr_id_offset = offsetof(ngx_http_expr_complex_value_ctx_t, expr_id);

#if (NGX_EXT)
    setter = ngx_http_set_complex_value_msec_slot;
#else
    setter = ngx_http_expr_set_complex_value_msec_slot;
#endif

    return ngx_expr_call_ptr_slot(cf, cmd, conf, element_size,
                                  value_offset, expr_id_offset, setter);
}


char *
ngx_http_set_expr_complex_value_sec_slot(ngx_conf_t *cf,
    ngx_command_t *cmd, void *conf)
{
    size_t               element_size, value_offset, expr_id_offset;
    ngx_conf_handler_pt  setter;

    element_size = sizeof(ngx_http_expr_complex_value_ctx_t);
    value_offset = offsetof(ngx_http_expr_complex_value_ctx_t, value);
    expr_id_offset = offsetof(ngx_http_expr_complex_value_ctx_t, expr_id);

#if (NGX_EXT)
    setter = ngx_http_set_complex_value_sec_slot;
#else
    setter = ngx_http_expr_set_complex_value_sec_slot;
#endif

    return ngx_expr_call_ptr_slot(cf, cmd, conf, element_size,
                                  value_offset, expr_id_offset, setter);
}


ngx_int_t
ngx_http_get_expr_complex_value(ngx_http_request_t *r,
    ngx_array_t *values, ngx_str_t *value)
{
    size_t                                     element_size, expr_id_offset;
    ngx_http_expr_complex_value_ctx_t         *ctx;

    element_size = sizeof(ngx_http_expr_complex_value_ctx_t);
    expr_id_offset = offsetof(ngx_http_expr_complex_value_ctx_t, expr_id);

    ctx = ngx_conf_get_expr_ctx(r, values, element_size, expr_id_offset,
                                ngx_http_expr_eval);

    if (ctx == NULL || ctx->value == NULL
        || ctx->value == NGX_CONF_UNSET_PTR)
    {
        return NGX_DECLINED;
    }

    return ngx_http_complex_value(r, ctx->value, value);
}


size_t
ngx_http_get_expr_complex_value_size(ngx_http_request_t *r,
    ngx_array_t *values, size_t default_value)
{
    size_t                                     element_size, expr_id_offset;
    ngx_http_expr_complex_value_ctx_t         *ctx;

    element_size = sizeof(ngx_http_expr_complex_value_ctx_t);
    expr_id_offset = offsetof(ngx_http_expr_complex_value_ctx_t, expr_id);

    ctx = ngx_conf_get_expr_ctx(r, values, element_size, expr_id_offset,
                                ngx_http_expr_eval);

    if (ctx == NULL || ctx->value == NGX_CONF_UNSET_PTR) {
        return default_value;
    }

    return ngx_http_complex_value_size(r, ctx->value, default_value);
}


ngx_msec_t
ngx_http_get_expr_complex_value_msec(ngx_http_request_t *r,
    ngx_array_t *values, ngx_msec_t default_value)
{
    size_t                                     element_size, expr_id_offset;
    ngx_http_expr_complex_value_ctx_t         *ctx;

    element_size = sizeof(ngx_http_expr_complex_value_ctx_t);
    expr_id_offset = offsetof(ngx_http_expr_complex_value_ctx_t, expr_id);

    ctx = ngx_conf_get_expr_ctx(r, values, element_size, expr_id_offset,
                                ngx_http_expr_eval);

    if (ctx == NULL || ctx->value == NGX_CONF_UNSET_PTR) {
        return default_value;
    }

#if (NGX_EXT)
    return ngx_http_complex_value_msec(r, ctx->value, default_value);
#else
    return ngx_http_expr_complex_value_msec(r, ctx->value, default_value);
#endif
}


time_t
ngx_http_get_expr_complex_value_sec(ngx_http_request_t *r,
    ngx_array_t *values, time_t default_value)
{
    size_t                                     element_size, expr_id_offset;
    ngx_http_expr_complex_value_ctx_t         *ctx;

    element_size = sizeof(ngx_http_expr_complex_value_ctx_t);
    expr_id_offset = offsetof(ngx_http_expr_complex_value_ctx_t, expr_id);

    ctx = ngx_conf_get_expr_ctx(r, values, element_size, expr_id_offset,
                                ngx_http_expr_eval);

    if (ctx == NULL || ctx->value == NGX_CONF_UNSET_PTR) {
        return default_value;
    }

#if (NGX_EXT)
    return ngx_http_complex_value_sec(r, ctx->value, default_value);
#else
    return ngx_http_expr_complex_value_sec(r, ctx->value, default_value);
#endif
}


#if !(NGX_EXT)

static char *
ngx_http_expr_set_complex_value_msec_slot(ngx_conf_t *cf,
    ngx_command_t *cmd, void *conf)
{
    return ngx_http_expr_set_complex_value_time_slot(cf, cmd, conf, 0);
}


static char *
ngx_http_expr_set_complex_value_sec_slot(ngx_conf_t *cf,
    ngx_command_t *cmd, void *conf)
{
    return ngx_http_expr_set_complex_value_time_slot(cf, cmd, conf, 1);
}


static char *
ngx_http_expr_set_complex_value_time_slot(ngx_conf_t *cf,
    ngx_command_t *cmd, void *conf, ngx_uint_t is_sec)
{
    char  *p = conf;

    ngx_str_t                           *value;
    ngx_http_complex_value_t           **cv;
    ngx_http_compile_complex_value_t     ccv;
    ngx_http_expr_complex_value_time_t  *tcv;

    cv = (ngx_http_complex_value_t **) (p + cmd->offset);

    if (*cv != NGX_CONF_UNSET_PTR && *cv != NULL) {
        return "is duplicate";
    }

    tcv = ngx_palloc(cf->pool, sizeof(ngx_http_expr_complex_value_time_t));
    if (tcv == NULL) {
        return NGX_CONF_ERROR;
    }

    *cv = &tcv->value;
    value = cf->args->elts;

    ngx_memzero(&ccv, sizeof(ngx_http_compile_complex_value_t));

    ccv.cf = cf;
    ccv.value = &value[1];
    ccv.complex_value = *cv;

    if (ngx_http_compile_complex_value(&ccv) != NGX_OK) {
        return NGX_CONF_ERROR;
    }

    if (tcv->value.lengths) {
        return NGX_CONF_OK;
    }

    if (is_sec) {
        tcv->u.sec = ngx_parse_time(&tcv->value.value, 1);
        if (tcv->u.sec == (time_t) NGX_ERROR) {
            return "invalid value";
        }

    } else {
        tcv->u.msec = ngx_parse_time(&tcv->value.value, 0);
        if (tcv->u.msec == (ngx_msec_t) NGX_ERROR) {
            return "invalid value";
        }
    }

    return NGX_CONF_OK;
}


static ngx_msec_t
ngx_http_expr_complex_value_msec(ngx_http_request_t *r,
    ngx_http_complex_value_t *val, ngx_msec_t default_value)
{
    ngx_msec_t                           msec;
    ngx_str_t                            value;
    ngx_http_expr_complex_value_time_t  *tcv;

    if (val == NULL) {
        return default_value;
    }

    if (val->lengths == NULL) {
        tcv = (ngx_http_expr_complex_value_time_t *) val;
        return tcv->u.msec;
    }

    if (ngx_http_complex_value(r, val, &value) != NGX_OK) {
        return default_value;
    }

    msec = ngx_parse_time(&value, 0);

    if (msec == (ngx_msec_t) NGX_ERROR) {
        ngx_log_error(NGX_LOG_ERR, r->connection->log, 0,
                      "invalid msec \"%V\"", &value);
        return default_value;
    }

    return msec;
}


static time_t
ngx_http_expr_complex_value_sec(ngx_http_request_t *r,
    ngx_http_complex_value_t *val, time_t default_value)
{
    time_t                               sec;
    ngx_str_t                            value;
    ngx_http_expr_complex_value_time_t  *tcv;

    if (val == NULL) {
        return default_value;
    }

    if (val->lengths == NULL) {
        tcv = (ngx_http_expr_complex_value_time_t *) val;
        return tcv->u.sec;
    }

    if (ngx_http_complex_value(r, val, &value) != NGX_OK) {
        return default_value;
    }

    sec = ngx_parse_time(&value, 1);

    if (sec == (time_t) NGX_ERROR) {
        ngx_log_error(NGX_LOG_ERR, r->connection->log, 0,
                      "invalid sec \"%V\"", &value);
        return default_value;
    }

    return sec;
}

#endif
