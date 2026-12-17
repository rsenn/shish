#include "builtin_config.h"

#if BUILTIN_FETCH && defined(WASI_TTY)

#include "../../builtin.h"
#include "../../fdtable.h"
#include "../../sh.h"
#include "../../../lib/shell.h"
#include "../../../lib/str.h"
#include "../../../lib/byte.h"
#include "../../../lib/open.h"
#include "../../../lib/stralloc.h"
#include "../../../lib/fmt.h"
#include "../../../lib/alloc.h"
#include <errno.h>
#include <unistd.h>

/* the web host (web/wasi-host.js) does the request: an XMLHttpRequest in a helper worker, so http://,
 * https:// and CORS are the browser's. Errors are minus a WASI errno, which is wasi-libc's errno.
 *
 *   start  method, url, "Name: value\n" headers, body  -> 0, or -errno
 *   wait   blocks up to ms for a change, fills a struct net_progress, returns its state
 *   abort  cancels the request
 *   read   next bytes of the response body; 0 at the end
 *   head   the response header block; returns its length, copies up to len */
struct net_progress {
  int state;  /* 0 busy, 1 done, 2 failed */
  int phase;  /* 0 upload, 1 download */
  int loaded; /* bytes of this phase so far */
  int total;  /* bytes of this phase, -1 unknown */
  int status; /* HTTP status; the errno when failed */
};

__attribute__((import_module("wasi_net"), import_name("start"))) int wasi_net_start(const char* m, int ml, const char* u, int ul, const char* h, int hl, const void* b, int bl);
__attribute__((import_module("wasi_net"), import_name("wait"))) int wasi_net_wait(int ms, struct net_progress* p);
__attribute__((import_module("wasi_net"), import_name("abort"))) void wasi_net_abort(void);
__attribute__((import_module("wasi_net"), import_name("read"))) int wasi_net_read(void* p, int len);
__attribute__((import_module("wasi_net"), import_name("head"))) int wasi_net_head(void* p, int len);

const char help_fetch[] = "    HTTP and HTTPS requests (web build only; curl, wget and wput are front ends).\n    A progress bar is drawn on a terminal stderr unless -s/-q.\n"
                          "\n"
                          "    -o file         write the body to file (default stdout)\n"
                          "    -O              write to the file named by the URL's last component\n"
                          "    -X method       request method (default GET, POST with -d, PUT with -T)\n"
                          "    -H 'Name: val'  add a request header\n"
                          "    -d data         request body; @file reads a file, @- standard input\n"
                          "    -T file         PUT a file\n"
                          "    -r  -C offset   resume: fetch the rest of -o file (curl -C -, wget -c)\n"
                          "    -I              HEAD request\n"
                          "    -i              print the response headers before the body\n"
                          "    -f              fail on an HTTP status of 400 or more (status 22)\n"
                          "\n"
                          "    long options: --output -o, --remote-name -O, --request -X, --header -H,\n"
                          "    --data -d, --upload-file -T, --head -I, --include -i, --fail -f\n"
                          "    curl: -s -L accepted, no effect.   wget URL: -O file ('-' stdout), -q,\n"
                          "    --post-data=text, --post-file=file, --header=h.   wput file URL: PUT.\n"
                          "    The browser enforces CORS: the server must allow this page's origin.\n";

/* the file name a URL ends in: "https://h/a/x.tar?q=1" -> "x.tar", no name -> "index.html" */
static void
url_name(const char* url, stralloc* name) {
  size_t n = str_chr(url, '?'), i = str_chr(url, '#');

  if(i < n)
    n = i;
  for(i = n; i > 0 && url[i - 1] != '/'; --i) {}

  stralloc_zero(name);
  if(i == n)
    stralloc_cats(name, "index.html");
  else
    stralloc_catb(name, url + i, n - i);
  stralloc_catc(name, '\0');
}

/* "HTTP <status>\r\n" into dest, returns its length */
static size_t
status_line(char* dest, int st) {
  size_t n = fmt_ulong(dest + 5, st);

  byte_copy(dest, 5, "HTTP ");
  byte_copy(dest + 5 + n, 2, "\r\n");
  return 7 + n;
}

/* the body of -d / --post-data: text, @file or @- */
static int
load_body(stralloc* b, const char* v) {
  if(v[0] != '@') {
    stralloc_copys(b, v);
    return 0;
  }

  if(v[1] == '-' && !v[2]) {
    char buf[4096];
    int n;

    stralloc_zero(b);
    while((n = buffer_get_until(fd_in->r, buf, sizeof(buf), "", 0)) > 0)
      stralloc_catb(b, buf, n);
    return n < 0 ? -1 : 0;
  }

  if(slurp(v + 1, b) == -1)
    return -1;
  --b->len; /* slurp counts a NUL */
  return 0;
}

/* a whole file as the body, "-" is standard input */
static int
load_file(stralloc* b, const char* path) {
  if(!str_diff(path, "-"))
    return load_body(b, "@-");
  if(slurp(path, b) == -1)
    return -1;
  --b->len;
  return 0;
}

/* "512B", "37K", "1.2M" */
static size_t
fmt_size(char* d, unsigned long n) {
  size_t i = 0;
  unsigned long u = n < 1024 ? n : n < 1048576 ? n >> 10 : (n * 10) >> 20;

  if(n >= 1048576) {
    i = fmt_ulong(d, u / 10);
    d[i++] = '.';
    d[i++] = '0' + u % 10;
    d[i++] = 'M';
  } else {
    i = fmt_ulong(d, u);
    d[i++] = n < 1024 ? 'B' : 'K';
  }
  return i;
}

/* one line on stderr, redrawn in place: "dn [#########-----------]  45% 1.2M/2.7M" */
static void
draw_progress(const struct net_progress* p) {
  char l[80], *s = l;
  int i, w = 20, pct = p->total > 0 ? (int)((long long)p->loaded * 100 / p->total) : -1;

  *s++ = '\r';
  byte_copy(s, 3, p->phase ? "dn " : "up ");
  s += 3;
  if(pct >= 0) {
    *s++ = '[';
    for(i = 0; i < w; ++i)
      *s++ = i < pct * w / 100 ? '#' : '-';
    *s++ = ']';
    s += fmt_ulong(s, pct);
    *s++ = '%';
    *s++ = ' ';
  }
  s += fmt_size(s, p->loaded);
  if(p->total > 0) {
    *s++ = '/';
    s += fmt_size(s, p->total);
  }
  byte_copy(s, 4, "\033[K");
  s += 3;
  buffer_put(fd_err->w, l, s - l);
  buffer_flush(fd_err->w);
}

/* to the file, or stdout when fd is -1 */
static int
put_out(int fd, const char* p, size_t n) {
  if(fd < 0)
    return buffer_put(fd_out->w, p, n);

  while(n) {
    ssize_t w = write(fd, p, n);

    if(w <= 0)
      return -1;
    p += w;
    n -= w;
  }
  return 0;
}

int
builtin_fetch(int argc, char* argv[]) {
  stralloc hdr, body, name;
  const char *method = NULL, *out = NULL, *url;
  unsigned include = 0, fail = 0, remote = 0, has_body = 0, quiet = 0, resume = 0;
  long off = 0, at = -1;
  int c, fd = -1, st, ret = 0, wget = !str_diff(argv[0], "wget"), wput = !str_diff(argv[0], "wput");
  char buf[8192];

  stralloc_init(&hdr);
  stralloc_init(&body);
  stralloc_init(&name);

  while((c = shell_getopt_long(argc, argv, wget ? "O:qc" : wput ? "q" : "o:OX:H:d:T:iIfsLC:r", wget ? "output-document:=O quiet=q continue=c post-data:=\001 post-file:=\002 header:=H" : wput ? "quiet=q" : "output:=o remote-name=O request:=X header:=H data:=d upload-file:=T continue-at:=C include=i head=I fail=f silent=s location=L")) > 0) {
    switch(c) {
      case 'o':
      case 'O':
        if(c == 'O' && !wget)
          remote = 1;
        else
          out = shell_optarg;
        break;
      case 'X': method = shell_optarg; break;
      case 'H': stralloc_cats(&hdr, shell_optarg), stralloc_catc(&hdr, '\n'); break;
      case 'd':
      case 1:
        if(load_body(&body, shell_optarg) == -1)
          return builtin_error(argv, shell_optarg), 1;
        has_body = 1;
        break;
      case 'T':
      case 2:
        if(load_file(&body, shell_optarg) == -1)
          return builtin_error(argv, shell_optarg), 1;
        has_body = 1;
        if(c == 'T' && !method)
          method = "PUT";
        break;
      case 'i': include = 1; break;
      case 'I': method = "HEAD"; break;
      case 'f': fail = 1; break;
      case 's':
      case 'q': quiet = 1; break;
      case 'L': break;
      case 'C':
        /* curl -C offset, or -C - for the size of the file */
        for(at = 0; *shell_optarg >= '0' && *shell_optarg <= '9'; ++shell_optarg)
          at = at * 10 + *shell_optarg - '0';
        if(*shell_optarg)
          at = -1;
        resume = 1;
        break;
      case 'r':
      case 'c': resume = 1; break;
      default: return builtin_invopt(argv);
    }
  }

  if(wput) {
    /* wput file URL */
    if(!argv[shell_optind] || !argv[shell_optind + 1])
      return builtin_errmsg(argv, "usage: wput file URL", NULL), 1;
    if(load_file(&body, argv[shell_optind]) == -1)
      return builtin_error(argv, argv[shell_optind]), 1;
    has_body = 1;
    method = "PUT";
    ++shell_optind;
  }

  if(!(url = argv[shell_optind]) || argv[shell_optind + 1])
    return builtin_errmsg(argv, "usage: [options] URL", NULL), 1;

  /* wget and wput always fail on an error status; wget saves under the URL's name unless -O says otherwise */
  if(wget || wput)
    fail = 1;
  if(wget && !out)
    remote = 1;
  if(out && !str_diff(out, "-"))
    out = NULL, remote = 0;
  if(remote) {
    url_name(url, &name);
    out = name.s;
  }
  if(!method)
    method = has_body ? "POST" : "GET";

  /* resume: ask for the rest of the file; a server that answers 200 sends all of it again */
  if(resume && out) {
    if(at >= 0)
      off = at;
    else if((c = open_read(out)) != -1) {
      off = lseek(c, 0, SEEK_END);
      close(c);
    }
    if(off > 0) {
      char r[40];

      byte_copy(r, 13, "Range: bytes=");
      c = 13 + fmt_ulong(r + 13, off);
      stralloc_catb(&hdr, r, c);
      stralloc_cats(&hdr, "-\n");
    }
  }

  if((st = wasi_net_start(method, str_len(method), url, str_len(url), hdr.s ? hdr.s : "", hdr.len, body.s, body.len)) == 0) {
    struct net_progress pr;
    int bar = !quiet && isatty(fd_err->e), drawn = 0, last = -1;

    for(;;) {
      st = wasi_net_wait(100, &pr);
      if(st)
        break;
      if(wasi_tty_interrupted()) {
        wasi_net_abort();
        ret = 130;
        break;
      }
      if(pr.phase && off) {
        pr.loaded += off;
        if(pr.total > 0)
          pr.total += off;
      }
      if(bar && pr.loaded != last) {
        draw_progress(&pr);
        drawn = 1;
        last = pr.loaded;
      }
    }
    if(drawn) {
      buffer_puts(fd_err->w, "\r\033[K");
      buffer_flush(fd_err->w);
    }
    if(ret)
      goto done;
    st = st == 1 ? pr.status : -pr.status;
  }

  if(st < 0) {
    if(st == -EIO)
      builtin_errmsg(argv, (char*)url, "network error or blocked by CORS");
    else {
      errno = -st;
      builtin_error(argv, (char*)url);
    }
    ret = 1;
  } else if(off && st == 416) {
    if(!quiet)
      builtin_errmsg(argv, (char*)out, "already complete");
  } else if(fail && st >= 400) {
    char msg[16];

    byte_copy(msg, 5, "HTTP ");
    msg[5 + fmt_ulong(msg + 5, st)] = '\0';
    builtin_errmsg(argv, (char*)url, msg);
    ret = 22;
  } else if(out && (fd = off && st == 206 ? open_append(out) : open_trunc(out)) == -1) {
    builtin_error(argv, (char*)out);
    ret = 1;
  } else {
    if(include) {
      int n = wasi_net_head(buf, 0);
      char* h = alloc(n);

      wasi_net_head(h, n);
      put_out(fd, buf, status_line(buf, st));
      put_out(fd, h, n);
      put_out(fd, "\r\n", 2);
      alloc_free(h);
    }

    while((c = wasi_net_read(buf, sizeof(buf))) > 0)
      if(put_out(fd, buf, c) == -1) {
        builtin_error(argv, out ? (char*)out : "-");
        ret = 1;
        break;
      }

    if(fd >= 0)
      close(fd);
    else
      buffer_flush(fd_out->w);
  }

done:
  stralloc_free(&hdr);
  stralloc_free(&body);
  stralloc_free(&name);
  return ret;
}
#endif /* BUILTIN_FETCH */
