---
alwaysApply: true
---

# Network Proxy Fallback Rule

When running commands that need network access (git clone, curl, wget, package manager downloads, toolchain bootstrap, etc.):

1. Make the request directly first; do not set a proxy in advance.
2. If the network is unreachable (connection timeout, host cannot be resolved, connection refused, TLS handshake failure, etc.),
   retry that single command with temporary proxy environment variables:

   ```bash
   http_proxy=http://127.0.0.1:7899 https_proxy=http://127.0.0.1:7899 <command>
   ```

3. The proxy applies only to the current command; do not write it into the global environment or configuration files.
4. If it still fails with the proxy, stop retrying and report the failure reason to the user; do not retry repeatedly.
5. When delegating a subtask that needs network access, include this rule in the task description so the subagent can also fall back this way.
