#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 Guilherme de Menezes Furtado
"""Teste de ponta a ponta do glosfiles usando um pseudo-terminal (sem hardware)."""
import fcntl
import os
import pty
import re
import select
import shutil
import struct
import subprocess
import sys
import tempfile
import termios
import time
import zipfile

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

    def close(self):
        if self.proc.poll() is None:
            self.proc.terminate()
            try:
                self.proc.wait(timeout=2)
            except subprocess.TimeoutExpired:
                self.proc.kill()
        try:
            os.close(self.master)
        except OSError:
            pass


def base_env(home, lang_file=None):
    env = dict(os.environ)
    env["HOME"] = home
    env["TERM"] = "linux"
    env.pop("GLOSFILES_LANG", None)
    env.pop("GLOSFILES_LANG_FILE", None)
    env["LC_ALL"] = "C"
    env["LANG"] = "C"
    if lang_file:
        env["GLOSFILES_LANG_FILE"] = lang_file
    return env


def make_fixture(tmp):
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
    return home, other


def run(binary, qemu=None):
    tmp = tempfile.mkdtemp(prefix="glosfiles-pty-")
    s = None
    try:
        home, other = make_fixture(tmp)
        env = base_env(home)
        env["GLOSFILES_LANG"] = "pt"
        cmd = []
        if qemu:
            cmd.append(qemu)
        cmd += [binary, "--path", home, "--other", other, "--allow-write", tmp]
        s = Session(cmd, env)

        s.wait_for("Explorador R36S", label="tela inicial")
        s.wait_for("Livre: ", label="espaco livre")
        s.wait_for("alfa.txt", label="listagem")
        s.wait_for("Selecionado: pasta/", label="selecao inicial")
        s.wait_for("Tipo: pasta", label="linha de ociosidade")
        s.wait_for("Modificado: ", label="metadados")

        # Enter na pasta
        s.send(b"\r")
        s.wait_for("Selecionado: dentro.txt", label="entrou na pasta")
        s.wait_for("Tipo: arquivo", label="tipo arquivo")
        # Esc volta para home, selecionando a pasta
        s.send(b"\x1b", pause=0.25)
        s.wait_for("Selecionado: pasta/", label="voltou para home")
        # Down -> alfa.txt, X copia para o outro painel
        s.send(b"\x1b[B")
        s.wait_for("Selecionado: alfa.txt", label="selecao alfa")
        s.wait_for("Tam: ", label="tamanho na linha de ociosidade")
        s.send(b"x")
        s.wait_for("Copiado: alfa.txt", label="copia")
        assert os.path.exists(os.path.join(other, "alfa.txt")), "alfa nao copiou"
        with open(os.path.join(other, "alfa.txt")) as f:
            assert f.read() == "alfa-conteudo", "conteudo copiado errado"
        # Enter abre o leitor de texto; Esc volta para o painel mantendo alfa selecionado.
        s.send(b"\r")
        s.wait_for("Leitor: alfa.txt", label="leitor abriu alfa")
        s.wait_for("alfa-conteudo", label="conteudo no leitor")
        s.wait_for("B Voltar", label="dica do leitor")
        s.send(b"\x1b", pause=0.25)
        s.wait_for("Selecionado: alfa.txt", label="voltou do leitor para alfa")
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

        # Renomear: PageUp/PageDown (L1/R1) movem o cursor e ele pisca.
        s.send(b"\x1b[B")
        s.wait_for("Selecionado: alfa.txt", label="selecao alfa para renomear")
        s.send(b"m")
        s.wait_for("Renomear", label="menu com renomear")
        s.send(b"\x1b[B", pause=0.08)
        s.send(b"\x1b[B", pause=0.08)
        s.send(b"\r")
        s.wait_for("Novo nome:", label="teclado de renomear")
        s.wait_for("alfa.txt|", label="cursor visivel no nome")
        s.send(b"\x1b[5~")
        s.wait_for("alfa.tx|t", label="PageUp/L1 move o cursor para a esquerda")
        s.send(b"\x1b[6~")
        s.wait_for("alfa.txt|", label="PageDown/R1 move o cursor para a direita")
        strip_ansi = lambda text: re.sub(r"\x1b\[[0-9;?]*[A-Za-z]", "", text)
        s.mark = len(s.text)
        deadline = time.time() + 3.0
        saw_hidden = False
        while time.time() < deadline:
            s.read_for(0.1)
            if "| alfa.txt " in strip_ansi(s.text[s.mark:]):
                saw_hidden = True
                break
        assert saw_hidden, "cursor nao apagou no piscar"
        s.mark = len(s.text)
        deadline = time.time() + 3.0
        saw_visible = False
        while time.time() < deadline:
            s.read_for(0.1)
            if "| alfa.txt|" in strip_ansi(s.text[s.mark:]):
                saw_visible = True
                break
        assert saw_visible, "cursor nao voltou depois de piscar"
        s.send(b"\x1b", pause=0.25)
        s.wait_for("Operacao cancelada.", label="cancelou renomear")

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
        _ = REPO
        print("PASS pty pt:", " ".join(cmd))
    finally:
        if s is not None:
            s.close()
        shutil.rmtree(tmp, ignore_errors=True)


def run_english(binary, qemu=None):
    tmp = tempfile.mkdtemp(prefix="glosfiles-pty-en-")
    sessions = []
    try:
        home, other = make_fixture(tmp)
        lang_file = os.path.join(tmp, "lang.txt")
        env = base_env(home, lang_file)
        prefix = [qemu] if qemu else []

        # 1) --lang en: tela em ingles, copia e troca para portugues pelo menu.
        cmd = prefix + [binary, "--lang", "en", "--path", home, "--other", other,
                        "--allow-write", tmp]
        s = Session(cmd, env)
        sessions.append(s)
        s.wait_for("R36S File Explorer", label="tela inicial em ingles")
        s.wait_for("Free: ", label="espaco livre em ingles")
        s.wait_for("Selected: pasta/", label="selecao inicial em ingles")
        s.wait_for("Type: folder", label="ociosidade em ingles")
        s.wait_for("A Open  B Back", label="dicas em ingles")
        s.send(b"\x1b[B")
        s.wait_for("Selected: alfa.txt", label="selecao alfa em ingles")
        s.wait_for("Type: file", label="tipo arquivo em ingles")
        s.wait_for("Size: ", label="tamanho em ingles")
        s.send(b"x")
        s.wait_for("Copied: alfa.txt", label="copia em ingles")
        assert os.path.exists(os.path.join(other, "alfa.txt")), "alfa nao copiou em ingles"
        s.send(b"\r")
        s.wait_for("Viewer: alfa.txt", label="leitor em ingles")
        s.wait_for("alfa-conteudo", label="conteudo no leitor em ingles")
        s.wait_for("Up/Down scroll  L1/R1 page  B Back", label="dicas do leitor em ingles")
        s.send(b"\x1b", pause=0.25)
        s.wait_for("Selected: alfa.txt", label="voltou do leitor em ingles")
        s.send(b"m")
        s.wait_for("Language / Idioma: English", label="item de idioma")
        s.wait_for("Exit", label="menu em ingles")
        for _ in range(9):
            s.send(b"\x1b[B", pause=0.08)
        s.send(b"\r")
        # A tela inteira e redesenhada: o titulo vem antes da mensagem no quadro.
        s.wait_for("Explorador R36S", label="tela em portugues")
        s.wait_for("Idioma alterado para Portugues.", label="troca para portugues")
        with open(lang_file) as f:
            saved = f.read().strip()
        assert saved == "pt", "arquivo de idioma deveria conter pt, veio %r" % saved
        s.send(b"m")
        s.wait_for("Idioma / Language: Portugues", label="menu em portugues")
        s.send(b"\x1b[A")
        s.send(b"\r")
        rc = s.finish()
        assert rc == 0, "codigo de saida %r" % rc
        assert "\x1b[?1049l" in s.text, "terminal nao foi restaurado"

        # 2) Sem --lang e com LANG=en_US: o idioma salvo (pt) tem prioridade.
        env2 = base_env(home, lang_file)
        env2["LANG"] = "en_US.UTF-8"
        env2["LC_ALL"] = "en_US.UTF-8"
        cmd2 = prefix + [binary, "--path", home, "--other", other, "--allow-write", tmp]
        s2 = Session(cmd2, env2)
        sessions.append(s2)
        s2.wait_for("Explorador R36S", label="idioma salvo sobrepoe o LANG")
        s2.wait_for("Selecionado: pasta/", label="selecao em portugues")
        s2.send(b"m")
        s2.wait_for("Idioma / Language: Portugues", label="menu em portugues")
        s2.send(b"\x1b[A")
        s2.send(b"\r")
        rc = s2.finish()
        assert rc == 0, "codigo de saida %r" % rc

        # 3) Sem arquivo salvo: LANG=en_US escolhe ingles automaticamente.
        env3 = base_env(home, os.path.join(tmp, "sem-arquivo.txt"))
        env3["LANG"] = "en_US.UTF-8"
        env3["LC_ALL"] = "en_US.UTF-8"
        s3 = Session(cmd2, env3)
        sessions.append(s3)
        s3.wait_for("R36S File Explorer", label="ingles pelo LANG")
        s3.send(b"m")
        s3.wait_for("Language / Idioma: English", label="menu em ingles")
        s3.send(b"\x1b[A")
        s3.send(b"\r")
        rc = s3.finish()
        assert rc == 0, "codigo de saida %r" % rc

        # 4) Descoberta real de data/language ao lado do app.puppy (sem override de teste).
        app_dir = os.path.join(tmp, "app-manifest")
        os.makedirs(app_dir)
        app_copy = os.path.join(app_dir, "glosfiles")
        shutil.copy2(binary, app_copy)
        os.chmod(app_copy, 0o755)
        with open(os.path.join(app_dir, "app.puppy"), "w") as f:
            f.write("[ENTRY]\nNAME=glosfiles\nCOMMAND=./glosfiles\n")
        env4 = base_env(home)
        cmd4 = prefix + [app_copy, "--path", home, "--other", other, "--allow-write", tmp]
        s4 = Session(cmd4, env4)
        sessions.append(s4)
        s4.wait_for("Explorador R36S", label="app com manifesto inicia em portugues")
        s4.send(b"m")
        s4.wait_for("Idioma / Language: Portugues", label="menu no app com manifesto")
        for _ in range(9):
            s4.send(b"\x1b[B", pause=0.08)
        s4.send(b"\r")
        s4.wait_for("R36S File Explorer", label="troca para ingles no app com manifesto")
        s4.wait_for("Language changed to English.", label="mensagem de idioma em ingles")
        found = os.path.join(app_dir, "data", "language")
        assert os.path.isfile(found), "data/language nao foi criado ao lado do app.puppy"
        with open(found) as f:
            saved = f.read().strip()
        assert saved == "en", "data/language deveria conter en, veio %r" % saved
        s4.send(b"m")
        s4.wait_for("Language / Idioma: English", label="menu em ingles no app com manifesto")
        s4.send(b"\x1b[A")
        s4.send(b"\r")
        rc = s4.finish()
        assert rc == 0, "codigo de saida %r" % rc

        # Reabrir sem --lang: o data/language real deve manter o ingles.
        s5 = Session(cmd4, env4)
        sessions.append(s5)
        s5.wait_for("R36S File Explorer", label="data/language real manteve o ingles")
        s5.send(b"m")
        s5.wait_for("Language / Idioma: English", label="menu em ingles ao reabrir")
        s5.send(b"\x1b[A")
        s5.send(b"\r")
        rc = s5.finish()
        assert rc == 0, "codigo de saida %r" % rc

        # 4b) FIFO em data/language nao pode travar leitura nem escrita.
        app_fifo = os.path.join(tmp, "app-fifo")
        os.makedirs(os.path.join(app_fifo, "data"))
        app_fifo_bin = os.path.join(app_fifo, "glosfiles")
        shutil.copy2(binary, app_fifo_bin)
        os.chmod(app_fifo_bin, 0o755)
        with open(os.path.join(app_fifo, "app.puppy"), "w") as f:
            f.write("[ENTRY]\nNAME=glosfiles\nCOMMAND=./glosfiles\n")
        fifo_path = os.path.join(app_fifo, "data", "language")
        os.mkfifo(fifo_path)
        env4b = base_env(home)
        cmd4b = prefix + [app_fifo_bin, "--path", home, "--other", other, "--allow-write", tmp]
        s4b = Session(cmd4b, env4b)
        sessions.append(s4b)
        s4b.wait_for("Explorador R36S", label="FIFO de idioma nao trocou o idioma padrao")
        s4b.send(b"m")
        s4b.wait_for("Idioma / Language: Portugues", label="menu com FIFO de idioma")
        for _ in range(9):
            s4b.send(b"\x1b[B", pause=0.08)
        s4b.send(b"\r")
        s4b.wait_for("R36S File Explorer", label="troca de idioma sobre FIFO")
        assert os.path.isfile(fifo_path) and not os.path.islink(fifo_path), "data/language deveria virar arquivo regular"
        with open(fifo_path) as f:
            assert f.read().strip() == "en", "FIFO nao foi substituido por en"
        s4b.send(b"m")
        s4b.wait_for("Language / Idioma: English", label="menu em ingles apos FIFO")
        s4b.send(b"\x1b[A")
        s4b.send(b"\r")
        rc = s4b.finish()
        assert rc == 0, "codigo de saida %r" % rc

        # 4c) Precedencia: --lang > GLOSFILES_LANG > data/language > locale.
        env_pt = base_env(home)
        env_pt["GLOSFILES_LANG"] = "pt"
        out_pt = subprocess.run(prefix + [app_copy, "--help"], env=env_pt,
                                capture_output=True, text=True, timeout=10)
        assert out_pt.returncode == 0 and "Uso: glosfiles" in out_pt.stdout, \
            "GLOSFILES_LANG=pt deveria vencer o data/language salvo (en)"
        out_cli = subprocess.run(prefix + [app_copy, "--lang", "en", "--help"], env=env_pt,
                                 capture_output=True, text=True, timeout=10)
        assert out_cli.returncode == 0 and "Usage: glosfiles" in out_cli.stdout, \
            "--lang en deveria vencer GLOSFILES_LANG=pt"
        with open(os.path.join(app_dir, "data", "language"), "w") as f:
            f.write("pt\n")
        env_en = base_env(home)
        env_en["GLOSFILES_LANG"] = "en"
        out_en = subprocess.run(prefix + [app_copy, "--help"], env=env_en,
                                capture_output=True, text=True, timeout=10)
        assert out_en.returncode == 0 and "Usage: glosfiles" in out_en.stdout, \
            "GLOSFILES_LANG=en deveria vencer o data/language salvo (pt)"

        # 5) --lang valido vence GLOSFILES_LANG invalido; sem --lang o env invalido falha.
        env5 = base_env(home)
        env5["GLOSFILES_LANG"] = "xx"
        help_cmd = prefix + [binary, "--lang", "en", "--help"]
        out = subprocess.run(help_cmd, env=env5, capture_output=True, text=True, timeout=10)
        assert out.returncode == 0, "--lang en --help falhou com env invalido: %r" % out.stderr
        assert "Usage: glosfiles" in out.stdout, "ajuda nao saiu em ingles"
        bad_cmd = prefix + [binary, "--version"]
        out2 = subprocess.run(bad_cmd, env=env5, capture_output=True, text=True, timeout=10)
        assert out2.returncode == 2, "env invalido sem --lang deveria falhar"
        assert "GLOSFILES_LANG" in out2.stderr, "erro do env invalido nao explicado"
        fifo_env = os.path.join(tmp, "lang-fifo")
        os.mkfifo(fifo_env)
        env6 = base_env(home, fifo_env)
        out3 = subprocess.run(prefix + [binary, "--version"], env=env6,
                              capture_output=True, text=True, timeout=5)
        assert out3.returncode == 0, "--version travou ou falhou com FIFO no idioma"
        print("PASS pty en/pt:", " ".join(cmd))
    finally:
        for session in sessions:
            session.close()
        shutil.rmtree(tmp, ignore_errors=True)


def run_zip(binary, qemu=None):
    tmp = tempfile.mkdtemp(prefix="glosfiles-pty-zip-")
    s = None
    try:
        home = os.path.join(tmp, "home")
        other = os.path.join(tmp, "other")
        os.makedirs(os.path.join(home, "pasta"))
        os.makedirs(other)
        with open(os.path.join(home, "pasta", "arquivo.txt"), "w") as f:
            f.write("A" * 4000 + "fim\n")
        with zipfile.ZipFile(os.path.join(home, "extra.zip"), "w", zipfile.ZIP_DEFLATED) as z:
            z.writestr("extra/novo.txt", "conteudo vindo do zip\n" * 20)
            z.writestr("extra/sub/dois.txt", "dois")
        env = base_env(home)
        env["GLOSFILES_LANG"] = "pt"
        cmd = []
        if qemu:
            cmd.append(qemu)
        cmd += [binary, "--path", home, "--other", other, "--allow-write", tmp]
        s = Session(cmd, env)
        s.wait_for("Explorador R36S", label="tela inicial zip")
        s.wait_for("Selecionado: pasta/", label="pasta selecionada")

        # Compactar a pasta pasta/ -> pasta.zip (item 6 do menu: Compactar em ZIP)
        s.send(b"m")
        s.wait_for("Compactar em ZIP", label="menu compactar")
        for _ in range(6):
            s.send(b"\x1b[B", pause=0.08)
        s.send(b"\r")
        s.wait_for("ZIP criado: pasta.zip", label="zip criado")
        zpath = os.path.join(home, "pasta.zip")
        assert os.path.isfile(zpath), "pasta.zip nao foi criado"
        with zipfile.ZipFile(zpath) as z:
            assert z.testzip() is None, "pasta.zip corrompido pelo Python"
            assert z.read("pasta/arquivo.txt") == ("A" * 4000 + "fim\n").encode(), \
                "conteudo do pasta.zip errado"
            assert any(i.compress_type == zipfile.ZIP_DEFLATED for i in z.infolist()), \
                "pasta.zip nao usou Deflate em arquivo compressivel"

        # Selecionar extra.zip (extra.zip vem antes de pasta.zip) e extrair (item 5).
        s.send(b"\x1b[A", pause=0.15)
        s.wait_for("Selecionado: extra.zip", label="selecionou extra.zip")
        s.send(b"m")
        s.wait_for("Extrair ZIP", label="menu extrair")
        for _ in range(5):
            s.send(b"\x1b[B", pause=0.08)
        s.send(b"\r")
        s.wait_for("Extraido: extra.zip", label="zip extraido")
        with open(os.path.join(home, "extra", "novo.txt")) as f:
            assert f.read() == "conteudo vindo do zip\n" * 20, "extra/novo.txt errado"
        with open(os.path.join(home, "extra", "sub", "dois.txt")) as f:
            assert f.read() == "dois", "extra/sub/dois.txt errado"

        # Extrair de novo deve mostrar erro de destino existente.
        s.send(b"m")
        s.wait_for("Extrair ZIP", label="menu extrair de novo")
        for _ in range(5):
            s.send(b"\x1b[B", pause=0.08)
        s.send(b"\r")
        s.wait_for("ja existe", label="conflito de destino no zip")
        s.send(b"\r", pause=0.2)

        # Sair pelo menu.
        s.send(b"m")
        s.wait_for("Menu", label="menu para sair zip")
        s.send(b"\x1b[A")
        s.send(b"\r")
        rc = s.finish()
        assert rc == 0, "codigo de saida %r" % rc
        print("PASS pty zip:", " ".join(cmd))
    finally:
        if s is not None:
            s.close()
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
        run_english(os.path.abspath(args[0]), qemu)
        run_zip(os.path.abspath(args[0]), qemu)
    except Exception as exc:  # noqa: BLE001
        print("FALHA pty:", exc, file=sys.stderr)
        sys.exit(1)
