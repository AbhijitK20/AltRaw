//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#include "app/photoshop_locator.hpp"

#import <AppKit/AppKit.h>

namespace altraw {
auto IsPhotoshopBundle(const QString& path) -> bool {
  NSBundle* bundle = [NSBundle bundleWithPath:path.toNSString()];
  return [bundle.bundleIdentifier isEqualToString:@"com.adobe.Photoshop"] &&
         bundle.executablePath &&
         [NSFileManager.defaultManager isExecutableFileAtPath:bundle.executablePath];
}

auto PhotoshopLocator::Find() -> QList<PhotoshopInstallation> {
  QList<PhotoshopInstallation> entries;
  for (NSURL* url in [NSWorkspace.sharedWorkspace
           URLsForApplicationsWithBundleIdentifier:@"com.adobe.Photoshop"]) {
    NSBundle* bundle  = [NSBundle bundleWithURL:url];
    NSString* version = [bundle objectForInfoDictionaryKey:@"CFBundleShortVersionString"];
    entries.append({QString::fromNSString(version),
                    QString::fromNSString(url.lastPathComponent.stringByDeletingPathExtension),
                    QString::fromNSString(url.path)});
  }
  return Ordered(entries);
}

void PhotoshopLauncher::Open(const PhotoshopInstallation& app, const QStringList& paths,
                             std::function<void(QString)> failed) {
  if (paths.isEmpty()) return;
  NSMutableArray<NSURL*>* files = [NSMutableArray array];
  for (const auto& path : paths) [files addObject:[NSURL fileURLWithPath:path.toNSString()]];
  NSURL* url = [NSURL fileURLWithPath:app.executable_path.toNSString()];
  [NSWorkspace.sharedWorkspace openURLs:files
                   withApplicationAtURL:url
                          configuration:NSWorkspaceOpenConfiguration.configuration
                      completionHandler:^(NSRunningApplication*, NSError* error) {
                        if (error)
                          dispatch_async(dispatch_get_main_queue(), ^{
                            failed(QString::fromNSString(error.localizedDescription));
                          });
                      }];
}
}  // namespace altraw
