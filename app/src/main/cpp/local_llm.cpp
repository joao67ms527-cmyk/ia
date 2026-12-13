#include <jni.h>

#include "llama.h"

#include <algorithm>
#include <cstdint>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

std::mutex model_mutex;
llama_model * model = nullptr;
std::string loaded_model_path;
bool backend_initialized = false;

void throw_io_exception(JNIEnv * env, const char * message) {
    jclass exception_class = env->FindClass("java/io/IOException");
    if (exception_class != nullptr) {
        env->ThrowNew(exception_class, message);
    }
}

void append_utf8(std::string & output, uint32_t codepoint) {
    if (codepoint <= 0x7f) {
        output.push_back(static_cast<char>(codepoint));
    } else if (codepoint <= 0x7ff) {
        output.push_back(static_cast<char>(0xc0 | (codepoint >> 6)));
        output.push_back(static_cast<char>(0x80 | (codepoint & 0x3f)));
    } else if (codepoint <= 0xffff) {
        output.push_back(static_cast<char>(0xe0 | (codepoint >> 12)));
        output.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3f)));
        output.push_back(static_cast<char>(0x80 | (codepoint & 0x3f)));
    } else {
        output.push_back(static_cast<char>(0xf0 | (codepoint >> 18)));
        output.push_back(static_cast<char>(0x80 | ((codepoint >> 12) & 0x3f)));
        output.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3f)));
        output.push_back(static_cast<char>(0x80 | (codepoint & 0x3f)));
    }
}

std::string from_java_string(JNIEnv * env, jstring value) {
    if (value == nullptr) {
        throw std::runtime_error("Texto vazio.");
    }

    const jsize length = env->GetStringLength(value);
    const jchar * chars = env->GetStringChars(value, nullptr);
    if (chars == nullptr) {
        throw std::runtime_error("Não foi possível ler o texto recebido.");
    }

    std::string result;
    result.reserve(static_cast<size_t>(length) * 3);
    for (jsize i = 0; i < length; ++i) {
        uint32_t codepoint = chars[i];
        if (codepoint >= 0xd800 && codepoint <= 0xdbff &&
            i + 1 < length && chars[i + 1] >= 0xdc00 && chars[i + 1] <= 0xdfff) {
            codepoint = 0x10000 + ((codepoint - 0xd800) << 10) +
                (chars[++i] - 0xdc00);
        }
        append_utf8(result, codepoint);
    }
    env->ReleaseStringChars(value, chars);
    return result;
}

jstring to_java_string(JNIEnv * env, const std::string & value) {
    std::u16string result;
    result.reserve(value.size());
    for (size_t i = 0; i < value.size();) {
        const uint8_t first = static_cast<uint8_t>(value[i++]);
        uint32_t codepoint;
        size_t continuation_count;
        if (first < 0x80) {
            codepoint = first;
            continuation_count = 0;
        } else if ((first & 0xe0) == 0xc0) {
            codepoint = first & 0x1f;
            continuation_count = 1;
        } else if ((first & 0xf0) == 0xe0) {
            codepoint = first & 0x0f;
            continuation_count = 2;
        } else if ((first & 0xf8) == 0xf0) {
            codepoint = first & 0x07;
            continuation_count = 3;
        } else {
            codepoint = 0xfffd;
            continuation_count = 0;
        }

        bool valid = i + continuation_count <= value.size();
        for (size_t j = 0; valid && j < continuation_count; ++j) {
            const uint8_t next = static_cast<uint8_t>(value[i + j]);
            if ((next & 0xc0) != 0x80) {
                valid = false;
                break;
            }
            codepoint = (codepoint << 6) | (next & 0x3f);
        }
        if (!valid) {
            codepoint = 0xfffd;
        } else {
            i += continuation_count;
        }

        if (codepoint <= 0xffff) {
            result.push_back(static_cast<char16_t>(codepoint));
        } else if (codepoint <= 0x10ffff) {
            codepoint -= 0x10000;
            result.push_back(static_cast<char16_t>(0xd800 + (codepoint >> 10)));
            result.push_back(static_cast<char16_t>(0xdc00 + (codepoint & 0x3ff)));
        } else {
            result.push_back(static_cast<char16_t>(0xfffd));
        }
    }
    return env->NewString(
        reinterpret_cast<const jchar *>(result.data()),
        static_cast<jsize>(result.size())
    );
}

void free_model() {
    if (model != nullptr) {
        llama_model_free(model);
        model = nullptr;
        loaded_model_path.clear();
    }
}

void set_batch(
    llama_batch_ext * batch,
    const llama_token * tokens,
    int32_t token_count,
    llama_pos start_position
) {
    llama_batch_ext_clear(batch);
    for (int32_t i = 0; i < token_count; ++i) {
        const int32_t index = llama_batch_ext_add_token(batch, 0, tokens[i]);
        const llama_pos position = start_position + i;
        llama_batch_ext_set_pos(batch, index, &position);
    }
    llama_batch_ext_set_output_logits(batch, token_count - 1, true);
}

std::string generate(const std::string & system_text, const std::string & user_text) {
    std::lock_guard<std::mutex> lock(model_mutex);
    if (model == nullptr) {
        throw std::runtime_error("Selecione um modelo GGUF antes de conversar.");
    }

    const char * chat_template = llama_model_chat_template(model, nullptr);
    if (chat_template == nullptr) {
        throw std::runtime_error("O modelo não contém um template de conversa compatível.");
    }

    const llama_chat_message messages[] = {
        {"system", system_text.c_str()},
        {"user", user_text.c_str()}
    };
    const int32_t formatted_size = llama_chat_apply_template(
        chat_template, messages, 2, true, nullptr, 0
    );
    if (formatted_size <= 0) {
        throw std::runtime_error("Não foi possível formatar a conversa para este modelo.");
    }

    std::vector<char> formatted(static_cast<size_t>(formatted_size) + 1);
    const int32_t actual_size = llama_chat_apply_template(
        chat_template,
        messages,
        2,
        true,
        formatted.data(),
        static_cast<int32_t>(formatted.size())
    );
    if (actual_size <= 0 || actual_size > static_cast<int32_t>(formatted.size())) {
        throw std::runtime_error("Falha ao preparar o texto para o modelo.");
    }

    const llama_vocab * vocab = llama_model_get_vocab(model);
    const std::string prompt(formatted.data(), static_cast<size_t>(actual_size));
    const int prompt_token_count = -llama_tokenize(
        vocab,
        prompt.data(),
        static_cast<int32_t>(prompt.size()),
        nullptr,
        0,
        true,
        true
    );
    constexpr int max_output_tokens = 192;
    constexpr uint32_t context_size = 2048;
    if (prompt_token_count <= 0 ||
        prompt_token_count + max_output_tokens >= static_cast<int>(context_size)) {
        throw std::runtime_error("A pesquisa é longa demais para o contexto deste modelo.");
    }

    std::vector<llama_token> prompt_tokens(static_cast<size_t>(prompt_token_count));
    if (llama_tokenize(
            vocab,
            prompt.data(),
            static_cast<int32_t>(prompt.size()),
            prompt_tokens.data(),
            static_cast<int32_t>(prompt_tokens.size()),
            true,
            true
        ) < 0) {
        throw std::runtime_error("Não foi possível tokenizar o texto para o modelo.");
    }

    llama_context_params context_params = llama_context_default_params();
    context_params.n_ctx = context_size;
    context_params.n_batch = context_size;
    const unsigned int available_threads = std::thread::hardware_concurrency();
    const int thread_count = std::max(
        2,
        std::min(4, static_cast<int>(available_threads == 0 ? 4 : available_threads))
    );
    context_params.n_threads = thread_count;
    context_params.n_threads_batch = thread_count;

    llama_context * context = llama_init_from_model(model, context_params);
    if (context == nullptr) {
        throw std::runtime_error("Memória insuficiente para iniciar o modelo neste aparelho.");
    }
    llama_sampler * sampler = llama_sampler_chain_init(llama_sampler_chain_default_params());
    llama_batch_ext * batch = llama_batch_ext_init(context);
    if (sampler == nullptr || batch == nullptr) {
        if (batch != nullptr) {
            llama_batch_ext_free(batch);
        }
        if (sampler != nullptr) {
            llama_sampler_free(sampler);
        }
        llama_free(context);
        throw std::runtime_error("Não foi possível iniciar o mecanismo de geração.");
    }

    llama_sampler_chain_add(sampler, llama_sampler_init_temp(0.3f));
    llama_sampler_chain_add(sampler, llama_sampler_init_dist(LLAMA_DEFAULT_SEED));

    std::string response;
    try {
        const llama_token * next_tokens = prompt_tokens.data();
        int32_t next_token_count = static_cast<int32_t>(prompt_tokens.size());
        llama_pos position = 0;

        for (int i = 0; i < max_output_tokens; ++i) {
            set_batch(batch, next_tokens, next_token_count, position);
            if (llama_process(context, LLAMA_PROCESS_TYPE_DECODE, batch) != 0) {
                throw std::runtime_error("O modelo falhou ao processar o texto.");
            }
            position += next_token_count;

            const llama_token token = llama_sampler_sample(sampler, context, -1);
            if (llama_vocab_is_eog(vocab, token)) {
                break;
            }

            char piece[1024];
            const int piece_size = llama_token_to_piece(
                vocab, token, piece, sizeof(piece), 0, true
            );
            if (piece_size < 0) {
                throw std::runtime_error("O modelo retornou um token inválido.");
            }
            response.append(piece, static_cast<size_t>(piece_size));
            next_tokens = &token;
            next_token_count = 1;
        }
    } catch (...) {
        llama_batch_ext_free(batch);
        llama_sampler_free(sampler);
        llama_free(context);
        throw;
    }

    llama_batch_ext_free(batch);
    llama_sampler_free(sampler);
    llama_free(context);
    if (response.empty()) {
        throw std::runtime_error("O modelo não gerou uma resposta.");
    }
    return response;
}

}  // namespace

extern "C" JNIEXPORT void JNICALL
Java_com_example_shellassistant_LocalLlm_nativeLoadModel(
    JNIEnv * env,
    jobject,
    jstring path
) {
    try {
        const std::string model_path = from_java_string(env, path);
        std::lock_guard<std::mutex> lock(model_mutex);
        if (model != nullptr && loaded_model_path == model_path) {
            return;
        }
        free_model();
        if (!backend_initialized) {
            llama_backend_init();
            backend_initialized = true;
        }
        llama_model_params params = llama_model_default_params();
        params.n_gpu_layers = 0;
        model = llama_model_load_from_file(model_path.c_str(), params);
        if (model == nullptr) {
            throw std::runtime_error("Não foi possível carregar o arquivo GGUF. Confira o modelo e a memória disponível.");
        }
        loaded_model_path = model_path;
    } catch (const std::exception & error) {
        throw_io_exception(env, error.what());
    }
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_example_shellassistant_LocalLlm_nativeGenerate(
    JNIEnv * env,
    jobject,
    jstring system_text,
    jstring user_text
) {
    try {
        return to_java_string(
            env,
            generate(from_java_string(env, system_text), from_java_string(env, user_text))
        );
    } catch (const std::exception & error) {
        throw_io_exception(env, error.what());
        return nullptr;
    }
}

extern "C" JNIEXPORT void JNICALL
Java_com_example_shellassistant_LocalLlm_nativeUnloadModel(JNIEnv *, jobject) {
    std::lock_guard<std::mutex> lock(model_mutex);
    free_model();
    if (backend_initialized) {
        llama_backend_free();
        backend_initialized = false;
    }
}
