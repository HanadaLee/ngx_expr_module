#!/usr/bin/perl

# Tests for expr-aware nginx HTTP directives.

###############################################################################

use warnings;
use strict;

use Test::More;

use lib 'lib';
use Test::Nginx qw/ :DEFAULT http_content /;

###############################################################################

select STDERR; $| = 1;
select STDOUT; $| = 1;

my $t = Test::Nginx->new()
    ->has(qw/http sub ngx_expr_module/)
    ->plan(9);

$t->write_file_expand('nginx.conf', <<'EOF');

%%TEST_GLOBALS%%

daemon off;

events {
}

http {
    %%TEST_GLOBALS_HTTP%%

    server {
        listen       127.0.0.1:8080;
        server_name  localhost;

        expr in_list num_in $arg_value 1 $arg_last;
        expr in_range num_range $arg_value $arg_max;
        expr do_sub = $arg_sub 1;
        expr do_error = $arg_error 1;

        sub_filter_types text/plain;
        sub_filter_once off;

        when do_sub {
            sub_filter needle replaced;
        }

        when do_error {
            error_page 418 =200 /handled;
        }

        location = /list {
            default_type text/plain;
            when in_list {
                sub_filter needle matched;
            }
            return 200 'needle';
        }

        location = /range {
            default_type text/plain;
            when in_range {
                sub_filter needle matched;
            }
            return 200 'needle';
        }

        location = /sub {
            default_type text/plain;
            return 200 'before needle after';
        }

        location = /error {
            return 418;
        }

        location = /handled {
            internal;
            return 200 'handled';
        }
    }
}

EOF

$t->run();

###############################################################################

is(http_content(http_get('/sub?sub=1')), 'before replaced after',
    'conditional sub_filter applies on match');
is(http_content(http_get('/sub?sub=0')), 'before needle after',
    'conditional sub_filter is skipped on miss');

is(http_content(http_get('/list?value=002.00&last=2')), 'matched',
    'dynamic numeric list matches a later normalized value');
is(http_content(http_get('/list?value=2&last=3')), 'needle',
    'dynamic numeric list re-evaluates the last operand');
is(http_content(http_get('/range?value=-0.0&max=3')), 'matched',
    'single-bound numeric range includes negative zero');
is(http_content(http_get('/range?value=-0.1&max=3')), 'needle',
    'single-bound numeric range rejects negative numbers');

my $response = http_get('/error?error=1');
like($response, qr/^HTTP\/1\.1 200/, 'conditional error_page applies on match');
is(http_content($response), 'handled', 'conditional error_page target body');
like(http_get('/error?error=0'), qr/^HTTP\/1\.1 418/,
    'conditional error_page is skipped on miss');

###############################################################################
