// Copy to web_secrets.h (git-ignored) to protect the web UI with HTTP Basic authentication (user "admin").
// Without web_secrets.h the web UI is open to everyone on the local network. /m5status.php (read-only, for ShackDash) is never protected.
#pragma once
#define WEB_PASSWORD "change-me"
