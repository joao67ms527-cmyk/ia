# Assistente local para Android

O modelo GGUF escolhido pelo usuário roda no próprio aparelho via
[llama.cpp](https://github.com/ggml-org/llama.cpp), compilado pelo CMake para
Android. Não há servidor local nem serviço de inferência remoto. Para pesquisa
web, o app usa a busca rápida da
[Tavily API](https://docs.tavily.com/documentation/api-reference/endpoint/search);
as respostas são geradas localmente com os trechos encontrados, e o app mostra
as referências devolvidas pelo buscador em vez de aceitar URLs inventadas pelo
modelo. Isso confirma a origem da referência, não a verdade do conteúdo da
página. A pergunta é enviada à Tavily quando a pesquisa web está ativada.

O app baixa sob demanda o modelo Qwen3-0.6B Q2_K (296.238.784 bytes,
aproximadamente 283 MiB), verifica o SHA-256 e guarda os pesos no armazenamento
privado. O APK não inclui o modelo. A quantização reduz o espaço, mas também
reduz a qualidade das respostas; a velocidade depende do telefone. A chave
Tavily é opcional para conversa local e necessária para pesquisa web; informe-a
no app. Ela é armazenada localmente e não deve ser incluída no código ou em um
APK distribuído.

O acesso ao sistema continua restrito a comandos de diagnóstico permitidos,
sem root e com confirmação explícita.

Abra este diretório no Android Studio com JDK 17. Instale os componentes SDK,
NDK e CMake solicitados pelo Gradle. O CMake baixa a versão v1.1.1 do llama.cpp
na primeira compilação e gera bibliotecas `arm64-v8a`, para o Galaxy A07. O app
requer Android 8.0 ou mais recente e permissão
para exibir a janela flutuante.

Modelo e licença: [Qwen3-0.6B-GGUF no Hugging Face](https://huggingface.co/unsloth/Qwen3-0.6B-GGUF), Apache-2.0. O arquivo Q2_K e seu tamanho são listados no repositório do modelo.

O workflow `.github/workflows/build-android.yml` compila um APK release em um
runner do GitHub Actions quando há push para `main` ou por execução manual. O
APK fica disponível em **Actions → workflow run → Artifacts**. O build não
precisa da chave Tavily.
