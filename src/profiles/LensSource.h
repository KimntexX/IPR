#ifndef IPR_PROFILES_LENSSOURCE_H
#define IPR_PROFILES_LENSSOURCE_H

#include <QString>

// Where the profile of a lens comes from, for a photo whose recipe has none yet. The user's
// preference, shared by the opening, the prefetch and the batch exports; a photo already edited
// keeps the profile of its recipe.
namespace LensSource {

enum class Source {
    Automatic,   // Adobe's profiles where they are installed, then Lensfun's
    Adobe,       // Lightroom, Camera Raw or the free DNG Converter
    Lensfun      // the open database, downloaded on the user's request
};

Source preferred();
void setPreferred(Source source);

// As the preferences write it: "auto", "adobe", "lensfun". Any other name is Automatic.
Source fromName(const QString &name);
QString name(Source source);

// The profile to use for a camera and a lens, given the one found in the profile folders (empty
// when there is none): that one, Lensfun's or none, as the preference says.
QString profileFor(const QString &found, const QString &cameraMake, const QString &cameraModel,
                   const QString &lensMake, const QString &lensModel);

// A source was installed or removed, or the user asks for a new search: nothing found before holds.
void sourcesChanged();
// What an automatic choice depends on, for the keys of the decoded images.
QString cacheToken();

} // namespace LensSource

#endif // IPR_PROFILES_LENSSOURCE_H
