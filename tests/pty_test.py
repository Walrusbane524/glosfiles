#!/usr/bin/env python3
"""Teste de ponta a ponta do glosfiles usando um pseudo-terminal (sem hardware)."""
import fcntl
import os
import pty
import select
import shutil
import struct
import subprocess
import sys
import tempfile
import termios
import time

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


class Session:
    def __init__(self, cmd, env, cwd=None):
        self.master, slave = pty.openpty()
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 30, 80, 0, 0))
        self.proc = subprocess.Popen(
            cmd,
            stdin=slave,
            stdout=slave,
            stderr=slave,
            env=env,
            cwd=cwd,
            preexec_fn=os.setsid,
            close_fds=True,
        )
        os.close(slave)
        os.set_blocking(self.master, False)
        self.text = ""
        self.mark = 0

    def read_for(self, seconds):
        end = time.time() + seconds
        while time.time() < end:
            r, _, _ = select.select([self.master], [], [], max(0.0, end - time.time()))
            if not r:
                continue
            try:
                data = os.read(self.master, 65536)
            except BlockingIOError:
                continue
            except OSError:
                break
            if not data:
                break
            self.text += data.decode("utf-8", "replace")

    def wait_for(self, needle, timeout=5.0, label=""):
        end = time.time() + timeout
        while time.time() < end:
            idx = self.text.find(needle, self.mark)
            if idx >= 0:
                self.mark = idx + len(needle)
                return
            self.read_for(0.1)
        raise AssertionError(
            "nao apareceu %r%s; ultimos bytes: %r"
            % (needle, (" (" + label + ")") if label else "", self.text[-600:])
        )

    def send(self, data, pause=0.15):
        os.write(self.master, data)
        self.read_for(pause)

    def finish(self, timeout=5.0):
        end = time.time() + timeout
        while self.proc.poll() is None and time.time() < end:
            self.read_for(0.1)
        self.read_for(0.2)
        return self.proc.poll()


def run(binary, qemu=None):
    tmp = tempfile.mkdtemp(prefix="glosfiles-pty-")
    s = None
    try:
        home = os.path.join(tmp, "home")
        other = os.path.join(tmp, "other")
        os.makedirs(os.path.join(home, "pasta"))
        os.makedirs(other)
        with open(os.path.join(home, "pasta", "dentro.txt"), "w") as f:
            f.write("dentro")
        with open(os.path.join(home, "alfa.txt"), "w") as f:
            f.write("alfa-conteudo")
        with open(os.path.join(home, "beta.txt"), "w") as f:
            f.write("beta")

        env = dict(os.environ)
        env["HOME"] = home
        env["TERM"] = "linux"
        cmd = []
        if qemu:
            cmd.append(qemu)
        cmd += [binary, "--path", home, "--other", other, "--allow-write", tmp]
        s = Session(cmd, env)

        s.wait_for("Explorador R36S", label="tela inicial")
        s.wait_for("alfa.txt", label="listagem")
        s.wait_for("Selecionado: pasta", label="selecao inicial")

        # Enter na pasta
        s.send(b"\r")
        s.wait_for("Selecionado: dentro.txt", label="entrou na pasta")
        # Esc volta para home, selecionando a pasta
        s.send(b"\x1b", pause=0.25)
        s.wait_for("Selecionado: pasta", label="voltou para home")
        # Down -> alfa.txt, X copia para o outro painel
        s.send(b"\x1b[B")
        s.wait_for("Selecionado: alfa.txt", label="selecao alfa")
        s.send(b"x")
        s.wait_for("Copiado: alfa.txt", label="copia")
        assert os.path.exists(os.path.join(other, "alfa.txt")), "alfa nao copiou"
        with open(os.path.join(other, "alfa.txt")) as f:
            assert f.read() == "alfa-conteudo", "conteudo copiado errado"
        # Down -> beta.txt; menu > Apagar > Confirmar (Right + Enter)
        s.send(b"\x1b[B")
        s.wait_for("Selecionado: beta.txt", label="selecao beta")
        s.send(b"m")
        s.wait_for("Apagar", label="menu")
        for _ in range(4):
            s.send(b"\x1b[B")
        s.send(b"\r")
        s.wait_for("Apagar o arquivo:", label="confirmacao de apagar")
        s.send(b"\x1b[C")
        s.send(b"\r")
        s.wait_for("Apagado: beta.txt", label="apagado")
        assert not os.path.exists(os.path.join(home, "beta.txt")), "beta nao foi apagado"

        # Nova pasta: abre teclado virtual e cancela com Esc
        s.send(b"m")
        s.wait_for("Menu", label="menu para nova pasta")
        for _ in range(3):
            s.send(b"\x1b[B")
        s.send(b"\r")
        s.wait_for("Nome da pasta:", label="teclado virtual")
        s.send(b"\x1b", pause=0.25)
        s.wait_for("Operacao cancelada.", label="cancelou teclado")

        # Menu de locais abre e fecha
        s.send(b"\t")
        s.wait_for("Locais", label="menu de locais")
        s.wait_for("Saves (RetroArch)", label="locais conteudo")
        s.send(b"\x1b", pause=0.25)

        # Sair pelo menu (Up da primeira opcao vai para a ultima)
        s.send(b"m")
        s.wait_for("Menu", label="menu para sair")
        s.send(b"\x1b[A")
        s.send(b"\r")
        rc = s.finish()
        if rc != 0:
            raise AssertionError("codigo de saida %r" % rc)
        if "\x1b[?1049l" not in s.text:
            raise AssertionError("terminal nao foi restaurado")
        # Evita variavel nao usada
        _ = REPO
        print("PASS pty:", " ".join(cmd))
    finally:
        if s is not None:
            if s.proc.poll() is None:
                s.proc.terminate()
                try:
                    s.proc.wait(timeout=2)
                except subprocess.TimeoutExpired:
                    s.proc.kill()
            try:
                os.close(s.master)
            except OSError:
                pass
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    args = sys.argv[1:]
    qemu = None
    if len(args) >= 2 and args[0] == "--qemu":
        qemu = args[1]
        args = args[2:]
    if len(args) != 1:
        print("uso: pty_test.py [--qemu CAMINHO] BINARIO", file=sys.stderr)
        sys.exit(2)
    try:
        run(os.path.abspath(args[0]), qemu)
    except Exception as exc:  # noqa: BLE001
        print("FALHA pty:", exc, file=sys.stderr)
        sys.exit(1)
