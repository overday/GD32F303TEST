#ifndef FIRMWARE_ROLE_H
#define FIRMWARE_ROLE_H

#if (defined(FIRMWARE_ROLE_O1) && defined(FIRMWARE_ROLE_O2)) || \
    (defined(FIRMWARE_ROLE_O1) && defined(FIRMWARE_ROLE_CHECK)) || \
    (defined(FIRMWARE_ROLE_O2) && defined(FIRMWARE_ROLE_CHECK))
#error "Only one firmware role can be enabled"
#endif

#if !defined(FIRMWARE_ROLE_O1) && !defined(FIRMWARE_ROLE_O2) && \
    !defined(FIRMWARE_ROLE_CHECK)
#define FIRMWARE_ROLE_O1 1
#endif

#if defined(FIRMWARE_ROLE_CHECK)
#define FIRMWARE_ROLE_TEXT          "check"
#define FIRMWARE_ROLE_SUPPORT_O1    0U
#define FIRMWARE_ROLE_SUPPORT_O2    0U
#define FIRMWARE_ROLE_SUPPORT_CHECK 1U
#elif defined(FIRMWARE_ROLE_O2)
#define FIRMWARE_ROLE_TEXT       "o2"
#define FIRMWARE_ROLE_SUPPORT_O1 0U
#define FIRMWARE_ROLE_SUPPORT_O2 1U
#define FIRMWARE_ROLE_SUPPORT_CHECK 0U
#else
#define FIRMWARE_ROLE_TEXT       "o1"
#define FIRMWARE_ROLE_SUPPORT_O1 1U
#define FIRMWARE_ROLE_SUPPORT_O2 0U
#define FIRMWARE_ROLE_SUPPORT_CHECK 0U
#endif

#endif
