#ifndef IPR_TESTS_PATIENCE_H
#define IPR_TESTS_PATIENCE_H

// How much longer the tests wait under the sanitizers (IPR_SANITIZERS), where everything is several times
// slower: the delays of a test say that something ends, not how fast.
#if defined(__SANITIZE_ADDRESS__)
#define IPR_WATCHED 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define IPR_WATCHED 1
#endif
#endif

#ifdef IPR_WATCHED
inline constexpr int Patience = 10;
#else
inline constexpr int Patience = 1;
#endif

#endif // IPR_TESTS_PATIENCE_H
