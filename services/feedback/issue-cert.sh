#!/bin/sh
# Run on the feedback host. Only ca.pem (public) goes into the client.
set -eu
umask 077
dir=/etc/gams-feedback
install -d -m 0700 "$dir"
cd "$dir"
if [ ! -e ca.pem ] && [ ! -e ca.key ]; then
    cat >ca.cnf <<'EOF'
[req]
distinguished_name = dn
x509_extensions = v3_ca
[dn]
[v3_ca]
basicConstraints=critical,CA:TRUE,pathlen:0
keyUsage=critical,keyCertSign,cRLSign
subjectKeyIdentifier=hash
EOF
    openssl req -config ca.cnf -x509 -newkey rsa:3072 -nodes -days 3650 -sha256 -subj '/CN=GAMS Feedback CA' \
        -keyout ca.key -out ca.pem
fi
tmp=$(mktemp -d ./issue.XXXXXX)
trap 'rm -f "$tmp/key" "$tmp/request" "$tmp/leaf" "$tmp/extensions"; rmdir "$tmp"' EXIT
openssl req -new -newkey rsa:3072 -nodes -subj '/CN=114.55.10.104' -keyout "$tmp/key" -out "$tmp/request"
cat > "$tmp/extensions" <<'EOF'
subjectAltName=IP:114.55.10.104,DNS:feedback.gams.invalid
basicConstraints=critical,CA:FALSE
keyUsage=critical,digitalSignature,keyEncipherment
extendedKeyUsage=serverAuth
subjectKeyIdentifier=hash
authorityKeyIdentifier=keyid
EOF
openssl x509 -req -sha256 -days 730 -in "$tmp/request" -CA ca.pem -CAkey ca.key -CAcreateserial \
    -extfile "$tmp/extensions" -out "$tmp/leaf"
openssl verify -verify_ip 114.55.10.104 -CAfile ca.pem "$tmp/leaf"
mv "$tmp/key" server.key
mv "$tmp/leaf" server.pem
